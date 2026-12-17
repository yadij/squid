/*
 * Copyright (C) 1996-2026 The Squid Software Foundation and contributors
 *
 * Squid software is distributed under GPLv2+ license and includes
 * contributions from numerous individuals and organizations.
 * Please see the COPYING and CONTRIBUTORS files for details.
 */

#include "squid.h"
#include "debug/Stream.h"
#include "http/Tokenizer.h"
#include "SquidConfig.h"
#include "sbuf/Stream.h"

static int
ErrorLevel()
{
    return Config.onoff.relaxed_header_parser < 0 ? DBG_IMPORTANT : 5;
}

const CharacterSet &
Http::Tokenizer::RelaxedDelimiterCharacters()
{
    // RFC 7230 section 3.5
    // tolerant parser MAY accept any of SP, HTAB, VT (%x0B), FF (%x0C),
    // or bare CR as whitespace between request-line fields
    static const CharacterSet RelaxedDels =
        (CharacterSet::SP +
         CharacterSet::HTAB +
         CharacterSet("VT,FF","\x0B\x0C") +
         CharacterSet::CR).rename("relaxed-WSP");

    return RelaxedDels;
}

const CharacterSet &
Http::Tokenizer::WhitespaceCharacters()
{
    return Config.onoff.relaxed_header_parser ?
           RelaxedDelimiterCharacters() : CharacterSet::WSP;
}

const CharacterSet &
Http::Tokenizer::DelimiterCharacters()
{
    return Config.onoff.relaxed_header_parser ?
           RelaxedDelimiterCharacters() : CharacterSet::SP;
}

void
Http::Tokenizer::skipBws(const char *description, const CharacterSet &bwsChars)
{
    /*
     * RFC 9110 section 5.6.3 :
     *  A recipient MUST parse for such bad whitespace and
     *  remove it before interpreting the protocol element.
     *
     *  Any content known to be defined as BWS MAY be removed
     *  before interpreting it or forwarding the message
     *  downstream.
     */
    const auto count = skipAll(bwsChars);

    if (atEnd())
        throw InsufficientInput(); // even if count is positive

    if (count) {
        // Generating BWS is a MUST-level violation for the sender, so warn about it as needed.
        debugs(33, ErrorLevel(), description << ", found " << count << " BWS octets");
    }
    // else we successfully "parsed" an empty BWS sequence

    // success: no more BWS characters expected
}

bool
Http::Tokenizer::quotedPair(const char *description, char &unescaped)
{
    // special case: no input
    if (atEnd())
        throw InsufficientInput();

    const SBuf checkpoint = buf();
    if (!skip('\\'))
        return false;

    // special case: only the slash present
    if (atEnd()) {
        reset(checkpoint);
        throw InsufficientInput();
    }

    /* RFC 9110 section 5.6.4
     *
     * The backslash octet ("\") can be used as a single-octet quoting
     * mechanism within quoted-string and comment constructs.  Recipients
     * that process the value of a quoted-string MUST handle a quoted-pair
     * as if it were replaced by the octet following the backslash.
     *
     *   quoted-pair    = "\" ( HTAB / SP / VCHAR / obs-text )
     */
    static const CharacterSet qPairChars = (CharacterSet::HTAB + CharacterSet::SP + CharacterSet::VCHAR + CharacterSet::OBSTEXT).rename("quoted-pair");
    if (qPairChars[buf()[0]]) {
        unescaped = buf()[0];
        return success(1);
    }

    reset(checkpoint);
    throw TextException(ToSBuf("invalid escaped character in quoted-pair ", description), Here());
}

/**
 * Governed by:
 *  - RFC 1945 section 2.1 (HTTP version 0.9 and 1.0)
 *  "
 *    A string of text is parsed as a single word if it is quoted using
 *    double-quote marks.
 *
 *        quoted-string  = ( <"> *(qdtext) <"> )
 *
 *        qdtext         = <any CHAR except <"> and CTLs,
 *                         but including LWS>
 *
 *    Single-character quoting using the backslash ("\") character is not
 *    permitted in HTTP/1.0.
 *  "
 *
 *  - RFC 9110 section 5.6.4 (HTTP version 1.1 and later)
 *  "
 *    A string of text is parsed as a single value if it is quoted using
 *    double-quote marks.
 *
 *    quoted-string  = DQUOTE *( qdtext / quoted-pair ) DQUOTE
 *    qdtext         = HTAB / SP /%x21 / %x23-5B / %x5D-7E / obs-text
 *    obs-text       = %x80-FF
 *  "
 */
SBuf
Http::Tokenizer::quotedString(const char *description, const bool http1p0)
{
    // a quoted-string has at least 2*DQUOTE
    if (buf().length() < 2)
        throw InsufficientInput();

    SBuf checkpoint = buf();

    if (!skipOne(CharacterSet::DQUOTE))
        throw TextException(ToSBuf("invalid input while expecting an HTTP quoted-string ", description), Here());

    /*
     * Latest 'qdtext' characterset is defined in CharacterSet::QDTEXT
     *
     * RFC 1945 defines:
     *
     *  qdtext         = <any CHAR except <"> and CTLs,
     *                   but including LWS>
     *
     * Which has notable differences from HTTP/1.1:
     * - excludes 0x80-0xFF (UTF-8), and
     * - includes 0x5C ('\') as a regular character.
     * - includes 0x0A (LF) and 0x0D (CR)
     */
    static const CharacterSet lwsChars = (CharacterSet::WSP + CharacterSet::CR + CharacterSet::LF).rename("LWS (HTTP/1.0)");
    static const CharacterSet qdtext1p0 = (CharacterSet::CHAR - CharacterSet::DQUOTE - CharacterSet::CTL + lwsChars).rename("qdtext (HTTP/1.0)");

    // best we can do is a conditional reference since http1p0 value may change per-client
    const CharacterSet &tokenChars = (http1p0 ? qdtext1p0 : CharacterSet::QDTEXT);

    SBuf parsedToken;

    while (!atEnd()) {
        SBuf qdText;
        if (prefix(qdText, tokenChars))
            parsedToken.append(qdText);

        char found;
        try {
            if (!http1p0 && quotedPair(description, found)) {
                parsedToken.append(found);
                continue;
            }
        } catch (...) {
            reset(checkpoint);
            throw;
        }

        if (skipOne(CharacterSet::DQUOTE))
            return parsedToken; // may be empty

        if (atEnd())
            break;

        reset(checkpoint);
        throw TextException(ToSBuf("invalid bytes for set ", tokenChars.name, " ", description), Here());
    }

    reset(checkpoint);
    throw InsufficientInput();
}

SBuf
Http::Tokenizer::tokenOrQuotedString(const char *description, const bool http1p0)
{
    if (!atEnd() && CharacterSet::DQUOTE[buf()[0]])
        return quotedString(description, http1p0);

    return token(description);
}

SBuf
Http::Tokenizer::comment(const char *description, const bool http1p0)
{
    // a comment has at least open and close parentheses
    if (buf().length() < 2)
        throw InsufficientInput();

    SBuf checkpoint = buf();

    if (!skipOne(CharacterSet::DQUOTE))
        throw TextException(ToSBuf("invalid input while expecting an HTTP quoted-string ", description), Here());

    /*
     * Latest 'ctext' characterset is defined in CharacterSet::CTEXT
     *
     * RFC 1945 defines:
     *
     *  ctext  = <any TEXT excluding "(" and ")">
     *  TEXT   = <any OCTET except CTLs, but including LWS>
     *
     * Which has notable differences from HTTP/1.1:
     * - includes 0x0A (LF) and 0x0D (CR)
     */
    static const CharacterSet ctext1p0 = (CharacterSet::CTEXT + CharacterSet::CR + CharacterSet::LF).rename("ctext (HTTP/1.0)");

    // best we can do is a conditional reference since http1p0 value may change per-client
    const CharacterSet &tokenChars = (http1p0 ? ctext1p0 : CharacterSet::CTEXT);

    SBuf parsedToken;
    size_t nesting = 0;

    while (!atEnd()) {
        SBuf cText;
        if (prefix(cText, tokenChars))
            parsedToken.append(cText);

        if (skip('(')) {
            ++nesting;
            parsedToken.append('(');
            continue;
        }

        char qc;
        try {
            if (!http1p0 && quotedPair(description, qc)) {
                // leave \-escape in nested comments
                if (nesting)
                    parsedToken.append('\\');
                parsedToken.append(qc);
                continue;
            }
        } catch (...) {
            reset(checkpoint);
            throw;
        }

        if (skip(')')) {
            // leave the parentheses arround nested comments
            if (nesting--) {
                parsedToken.append(')');
                continue;
            }
            return parsedToken; // may be empty
        }

        if (atEnd())
            break;

        reset(checkpoint);
        throw TextException(ToSBuf("invalid bytes for set ", tokenChars.name, " ", description), Here());
    }

    reset(checkpoint);
    throw InsufficientInput();
}

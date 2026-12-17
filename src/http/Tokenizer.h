/*
 * Copyright (C) 1996-2026 The Squid Software Foundation and contributors
 *
 * Squid software is distributed under GPLv2+ license and includes
 * contributions from numerous individuals and organizations.
 * Please see the COPYING and CONTRIBUTORS files for details.
 */

#ifndef SQUID_SRC_HTTP_TOKENIZER_H
#define SQUID_SRC_HTTP_TOKENIZER_H

#include "parser/Tokenizer.h"

namespace Http
{

/**
 * Lexical processor to tokenize a buffer containing HTTP.
 *
 * This class extends the generic tokenizer to process
 * the HTTP version-agnostic lexicon defined in RFC 9110.
 */
class Tokenizer : public ::Parser::Tokenizer
{
public:
    Tokenizer(const SBuf &s) : ::Parser::Tokenizer(s) {}

    /// Whitespace between regular protocol elements.
    /// Seen in RFCs as BWS, SP or HTAB but may be "relaxed" by us.
    /// See also: DelimiterCharacters().
    static const CharacterSet &WhitespaceCharacters();

    /// Whitespace between protocol elements in restricted contexts like
    /// request line, status line, asctime-date, and credentials
    /// Seen in RFCs as SP but may be "relaxed" by us.
    /// See also: WhitespaceCharacters().
    /// XXX: Misnamed and overused.
    static const CharacterSet &DelimiterCharacters();

    /// characters HTTP permits tolerant parsers to accept as delimiters
    /// See also: DelimiterCharacters().
    static const CharacterSet &RelaxedDelimiterCharacters();

    //// Process RFC 9110 section 5.6.3 OWS ("optional" whitespace).
    void skipOws() { skipAll(CharacterSet::WSP); }

    /// Process RFC 9110 section 5.6.3 RWS ("required" whitespace).
    /// \returns true when at least 1 WSP character was skipped
    bool skipRws() { return (skipAll(CharacterSet::WSP) != 0); }

    /** Process RFC 9110 section 5.6.3 BWS ("bad" whitespace).
     *
     * Skips and, if needed, warns about any BWS found.
     *
     * \throws InsufficientInput when the end of BWS cannot be confirmed.
     */
    void skipBws(const char *description, const CharacterSet &bwsChars = WhitespaceCharacters());

    /** Process RFC 9110 section 5.6.4 quoted-pair
     *
     * Unescapes an HTTP quoted-pair while dealing with possibly
     * incomplete input typical for incremental text parsers.
     *
     * \throws InsufficientInput as appropriate, including on unterminated tokens
     * \returns whether a quoted-pair was found
     */
    bool quotedPair(const char *description, char &);

    /** Process RFC 9110 section 5.6.4 quoted-string
     *
     * Extracts an HTTP quoted-string while dealing with possibly
     * incomplete input typical for incremental text parsers.
     * Unescapes escaped characters in HTTP/1.1 quoted strings.
     * With optional downgrade to legacy HTTP/1.0 parsing (no \-escape support).
     *
     * \param http1p0 whether to prohibit \-escaped characters in quoted strings
     * \throws InsufficientInput as appropriate, including on unterminated tokens
     * \returns extracted quoted string (without quotes)
     */
    SBuf quotedString(const char *description, const bool http1p0 = false);

    /** Process RFC 9110 section 5.6.2 token
     *
     * Extracts an HTTP token while dealing with possibly
     * incomplete input typical for incremental text parsers.
     *
     * \throws InsufficientInput as appropriate, including on unterminated tokens
     * \returns extracted token (if found)
     */
    SBuf token(const char *description) { return prefix(description, CharacterSet::TCHAR); }

    /**
     * Extracts either an HTTP token or quoted-string.
     *
     * \copydoc Http::Tokenizer::token(const char *)
     *
     * \copydoc Http::Tokenizer::quotedString(const char *, const bool)
     *
     * \returns extracted token or quoted string (without quotes)
     */
    SBuf tokenOrQuotedString(const char *description, const bool http1p0 = false);

    /** Process RFC 9110 section 5.6.3 comment
     *
     * HTTP permits comments to be nested inside comments.
     * Unescapes escaped characters in HTTP/1.1 quoted strings, unless
     * escaping lays within nested comments.
     * With optional downgrade to legacy HTTP/1.0 parsing (no \-escape support).
     *
     * \throws InsufficientInput as appropriate, including on unterminated comment
     * \returns extracted string (outer parentheses removed)
     */
    SBuf comment(const char *description, const bool http1p0 = false);
};

} // namespace Http

#endif /* SQUID_SRC_HTTP_TOKENIZER_H */

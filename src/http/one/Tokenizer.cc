/*
 * Copyright (C) 1996-2026 The Squid Software Foundation and contributors
 *
 * Squid software is distributed under GPLv2+ license and includes
 * contributions from numerous individuals and organizations.
 * Please see the COPYING and CONTRIBUTORS files for details.
 */

#include "squid.h"
#include "http/one/Parser.h"
#include "http/one/Tokenizer.h"
#include "parser/Tokenizer.h"

SBuf
Http::One::tokenOrQuotedString(Parser::Tokenizer &tok, const bool http1p0)
{
    if (tok.atEnd())
        throw InsufficientInput();

    if (CharacterSet::DQUOTE[tok.buf()[0]])
        return dynamic_cast<Http::Tokenizer*>(&tok)->quotedString(" after [unknown]", http1p0);

    SBuf checkpoint = tok.buf();
    SBuf parsedToken;
    if (!tok.prefix(parsedToken, CharacterSet::TCHAR))
        throw TexcHere("invalid input while expecting an HTTP token");

    if (tok.atEnd()) {
        tok.reset(checkpoint);
        throw InsufficientInput();
    }

    // got the complete token
    return parsedToken;
}


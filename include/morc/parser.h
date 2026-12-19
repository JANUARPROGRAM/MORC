#ifndef MORC_PARSER_H
#define MORC_PARSER_H
#include "morc/ast.h"
#include "morc/diag.h"
#include "morc/lexer.h"

/* Mengembalikan NULL bila ada kesalahan sintaks (diagnostik sudah dicatat di dl).
   M1: parser berhenti pada kesalahan sintaks pertama. */
Node *parse_program(const TokenVec *tv, MorcDiagList *dl, MorcArena *ar);

/* Mengurai teks anotasi tipe (mis. "Array<Int>?") menjadi node TYPE; NULL bila tidak valid. */
Node *parse_type_text(const char *text, MorcDiagList *dl, MorcArena *ar);

#endif

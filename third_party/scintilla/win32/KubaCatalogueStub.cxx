// Minimal catalogue stub for KubaTerm: Scintilla is used with the container lexer,
// so no built-in lexer modules are linked.
#include "ILexer.h"
#include "Scintilla.h"
#include "SciLexer.h"
#include "LexerModule.h"
#include "Catalogue.h"

namespace Scintilla {
const LexerModule *Catalogue::Find(int) { return nullptr; }
const LexerModule *Catalogue::Find(const char *) noexcept { return nullptr; }
void Catalogue::AddLexerModule(LexerModule *) {}
}

extern "C" int Scintilla_LinkLexers() { return 0; }

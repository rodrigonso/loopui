#pragma once

#include "ast.h"
#include <sstream>

namespace LoopShader
{
    std::string WriteHlsl(const Module& module);
    std::string WriteMsl(const Module& module);

    class Writer
    {
        std::string Construct(const Expr& e, std::span<const std::string> args) const;
        std::string Call(const Expr& e, const std::string& pad);
        std::string Expression(const Expr& e, const std::string& pad);
        bool NeedsStatements(const Expr& e, bool conditional = false) const;
        std::string MaskedWrite(const Statement& s, const std::string& pad, unsigned width);
        std::string SimpleStatement(const Statement& s, const std::string& pad);
        void Loop(const Statement& s, const std::string& pad);
        void Switch(const Statement& s, const std::string& pad, const std::string& outerContinue);
        void Statements(const std::vector<Statement>& body, const std::string& pad, const std::string& continueFlag = {});
        unsigned temporary = 0;
        const bool metal;

      protected:
        const Module& module;
        std::ostringstream out;
        bool dimensions = false;

        Writer(const Module& m, bool msl) : metal(msl), module(m) {}
        std::string Type(const std::string& type) const;
        void Arrays();
        void Constants();
        void Block(const std::vector<Statement>& body, const std::string& indent, const std::string& continueFlag = {});
        void CheckLayout(const Resource& r) const;
        unsigned WorkgroupSize(const Function& fn) const;
    };
}

#pragma once

#include "ast.h"
#include <sstream>

namespace LoopShader
{
    std::string WriteHlsl(const Module& module);
    std::string WriteMsl(const Module& module);

    class Writer
    {
        std::string Call(const Expr& e, const std::string& pad);
        std::string Expression(const Expr& e, const std::string& pad);
        bool NeedsStatements(const Expr& e, bool conditional) const;
        unsigned temporary = 0;
        const bool metal;

      protected:
        const Module& module;
        std::ostringstream out;
        bool dimensions = false;

        Writer(const Module& m, bool msl) : metal(msl), module(m) {}
        std::string Type(const std::string& type) const;
        void Constants();
        void Block(const std::vector<Statement>& body, const std::string& indent, const Expr* guard = nullptr);
        void CheckLayout(const Resource& r) const;
        unsigned WorkgroupSize(const Function& fn) const;
    };
}

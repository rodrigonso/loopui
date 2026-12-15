#pragma once

#include "ast.h"
#include <sstream>

namespace shaderc
{
    class Writer
    {
        std::string Call(const Expr& e);
        const bool metal;

      protected:
        const Module& module;
        std::ostringstream out;
        bool dimensions = false;

        Writer(const Module& m, bool msl) : metal(msl), module(m) {}
        std::string Type(const std::string& type) const;
        void Constants();
        std::string Expression(const Expr& e);
        void Block(const std::vector<Statement>& body, const std::string& indent);
        void CheckLayout(const Resource& r) const;
        unsigned WorkgroupSize(const Function& fn) const;
    };
}

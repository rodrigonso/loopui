#pragma once
#include "loopui/ui/ui.h"
#include "loopui/core/types/sstring.h"

namespace UI::Alert
{
    enum class Kind : u8
    {
        Info = 0,
        Success,
        Warning,
        Danger,
    };

    struct Options : OptionsBase<Options, OptionCap::Control>
    {
        Alert::Kind _Kind = Alert::Kind::Info;
        SString _ActionLabel = {};
        TextOptions _Title = {};
        TextOptions _Message = {};
        u8 _Dismissible : 1 = false;
        u8 _Banner : 1 = false;

        Options& Kind(Alert::Kind k)
        {
            _Kind = k;
            return *this;
        }
        Options& Info()
        {
            _Kind = Alert::Kind::Info;
            return *this;
        }
        Options& Success()
        {
            _Kind = Alert::Kind::Success;
            return *this;
        }
        Options& Warning()
        {
            _Kind = Alert::Kind::Warning;
            return *this;
        }
        Options& Danger()
        {
            _Kind = Alert::Kind::Danger;
            return *this;
        }
        Options& ActionLabel(SString label)
        {
            _ActionLabel = label;
            return *this;
        }
        Options& Dismissible(bool v = true)
        {
            _Dismissible = v;
            return *this;
        }
        Options& Title(const TextOptions& options)
        {
            _Title = options;
            return *this;
        }
        Options& Message(const TextOptions& options)
        {
            _Message = options;
            return *this;
        }
        Options& Banner(bool v = true)
        {
            _Banner = v;
            return *this;
        }
    };

    struct Result : ElementResult
    {
        static constexpr const SChar* TypeName = LOOPUI_S("alert");
        struct Data
        {
            SString Title = {};
            SString Message = {};
            Alert::Kind Kind = Alert::Kind::Info;
            bool Banner = false;
            bool Dismissible = false;
            ComponentSize Size = ComponentSize::Medium;
            Physical::Edges BodyPadding = {};
            bool Tall = false;
            SString ActionLabel = {};
        };
        static Json::Value CaptureData(const Data& data, SArena* arena);

        u8 Dismissed : 1 = false;
        u8 ActionActivated : 1 = false;
    };

    Element& Begin(const SChar* id, const Options& options = {});
    Element& BeginBody();
    void EndBody();
    Result End();

    Result Build(const SChar* id, SString title, SString message, const Options& options = {});

    Result BuildBanner(const SChar* id, SString title, SString message, const Options& options = {});
}

#pragma once
#include "CommonMacros.h"
#include "protocol_json.h"
#include "protocol_string.h"
#include "shared_string.h"
#include "typetraits.h"
#include "typetraits_builtins.h"    // IWYU pragma: keep
#include "visitor.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

// NOLINTBEGIN(readability-magic-numbers, cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)
namespace Stencil
{
template <typename T> struct Attribute<Stencil::AttributeType::Description, T>
{
    static std::string_view Value()
    {
#ifdef DEBUG
        return "<unspecified>";
#else
        return "";
#endif
    }
};

}    // namespace Stencil

namespace Stencil::CLI
{

enum class ValType
{
    Invalid,
    Indexable,
    Variant,
    Iterable,
    Primitive,
    Boolean,
};

enum class TokenType
{
    Invalid,
    Positional,
    LongOpt,
    OptVal,
};

SUPPRESS_WARNINGS_START
SUPPRESS_CLANG_WARNING("-Wunsafe-buffer-usage")

struct ArgcArgv
{
    int                argc;
    char const* const* argv;

    [[nodiscard]] auto   At(size_t index) const { return std::string_view(argv[index]); }
    [[nodiscard]] size_t Count() const { return static_cast<size_t>(argc); }
};

template <typename TStrArr> struct SpanStr
{
    TStrArr const* strList;

    [[nodiscard]] auto const& At(size_t index) const { return (*strList)[index]; }
    [[nodiscard]] size_t      Count() const { return std::size(*strList); }
};

SUPPRESS_WARNINGS_START
SUPPRESS_CLANG_WARNING("-Wnrvo")
template <typename T> struct ArgsIterator
{
    using Callback = void (*)(void* obj, ArgsIterator<T>& ctx);
    struct AutoPopTracker    // NOLINT
    {
        explicit AutoPopTracker(ArgsIterator& ctxIn LFTBND, ValType valtype, void* obj, Callback cb) : ctx(&ctxIn)
        {
            ctx->_stack[ctx->_stackTop] = {0, valtype, obj, cb};
            ctx->_stackTop++;
        }
        ~AutoPopTracker() { ctx->_stackTop--; }
        ArgsIterator* ctx{nullptr};
    };

    struct StackItem
    {
        size_t   positionalarg{};
        ValType  type{ValType::Invalid};
        void*    ptr{nullptr};
        Callback cb;
        // Generate help callbacks
        // Error context callbacks
    };

    explicit ArgsIterator(T&& ctxIn) : _ctx(std::move(ctxIn)), _current(SkipEmpty(0)), _currentVal(Peek()) {}
    [[nodiscard]] auto operator*() const { return _currentVal; }

    size_t SkipEmpty(size_t at)
    {
        size_t i = at;
        for (; i <= _ctx.Count() && _ctx.At(i).empty(); i++);
        return i;
    }

    std::pair<TokenType, std::string_view> Peek()
    {
        if (_current >= _ctx.Count()) { return {TokenType::Invalid, {}}; }
        std::string_view token(_ctx.At(_current));
        if (token.empty()) { throw std::logic_error("Didnt expect current token to be empty"); }
        if (token[0] == '-')
        {
            if (token.size() == 1) { return {TokenType::Invalid, {}}; }
            if (token[1] != '-') { TODO("handle short args"); }
            if (token.size() == 2)
            {
                EmptyStack();
                return {TokenType::Invalid, {}};
            }
            if (token == "--help")
            {
                _helpRequested = true;
                GenerateHelp();
                return {TokenType::Invalid, {}};
            }

            auto index = token.find('=');
            if (index == std::string_view::npos)    // longopt
            {
                return {TokenType::LongOpt, token.substr(2)};
            }
            if (_atOptVal) { return {TokenType::OptVal, token.substr(index + 1)}; }
            return {TokenType::LongOpt, token.substr(2, index - 2)};
        }
        return {TokenType::Positional, token};
    }

    auto MoveNext()
    {
        if (_currentVal.first == TokenType::LongOpt)
        {
            auto token = _ctx.At(_current);
            auto index = _currentVal.second.size() + 2;
            if (token.size() > _currentVal.second.size() + 2)
            {
                _atOptVal   = true;
                _currentVal = {TokenType::OptVal, token.substr(index + 1)};
                return _currentVal;
            }
        }

        _atOptVal   = false;
        _current    = SkipEmpty(_current + 1);
        _currentVal = Peek();
        if (_currentVal.first == TokenType::Positional) { _stack[_stackTop - 1].positionalarg++; }
        return _currentVal;
    }

    void               GenerateHelp();
    [[nodiscard]] bool Help() const { return _helpRequested; }
    [[nodiscard]] auto StackPos() const { return _stackTop - 1; }
    [[nodiscard]] auto CurrentStackItem() const { return _stack[_stackTop - 1]; }
    [[nodiscard]] bool Finished() const { return _current >= _ctx.Count(); }

    [[nodiscard]] auto PeekNext() const
    { return _current + 1 < _ctx.Count() ? std::pair{true, _ctx.At(_current + 1)} : std::pair{false, std::string_view{}}; }
    [[nodiscard]] bool Valid(size_t stackpos) const
    {
        assert(stackpos <= _stackTop);
        return stackpos == _stackTop - 1 && _current < _ctx.Count();
    }
    auto AutoPopOnReturn(ValType valtype, void* obj, Callback cb) LFTBND { return AutoPopTracker(*this, valtype, obj, cb); }
    void EmptyStack() { _stackTop = 0; }

    // void MoveBack() { current--; }

    private:
    T                        _ctx;
    std::array<StackItem, 8> _stack;
    size_t                   _stackTop{0};
    bool                     _helpRequested{false};
    size_t                   _current{0};
    bool                     _atOptVal{false};

    std::pair<TokenType, std::string_view> _currentVal;
};

template <typename, typename = void> struct IsSpecialized : std::false_type
{};

template <typename T> struct IsSpecialized<T, std::void_t<decltype(T{})>> : std::true_type
{};

template <typename T>
concept ConceptHasProtocolString = IsSpecialized<Stencil::SerDes<T, Stencil::ProtocolString>>::value;

static_assert(ConceptHasProtocolString<Timestamp>, "Chrono should be defined");
static_assert(ConceptHasProtocolString<uint64_t>, "uint64_t should be defined");
static_assert(!ConceptHasProtocolString<std::vector<std::string>>, "void");
static_assert(ConceptHasProtocolString<shared_string>, "shared_string");
static_assert(ConceptHasProtocolString<shared_wstring>, "shared_wstring");
static_assert(!ConceptIterable<shared_string>, "shared_string");

struct IterableValuesVisitors
{
    IterableValuesVisitors() = default;
    CLASS_DELETE_COPY_AND_MOVE(IterableValuesVisitors);
    virtual ~IterableValuesVisitors() = default;
};

template <typename TStr> inline bool AreEqual(std::string_view const& str1, TStr const& str2)
{
    auto it1 = str1.begin();    // NOLINT
    auto it2 = std::begin(str2);
    while (it1 != str1.end() && it2 != std::end(str2))
    {
        auto ch1 = std::tolower(*it1);
        auto ch2 = std::tolower(*it2);
        if (ch1 == ch2)
        {
            ++it1;
            ++it2;
            continue;
        }
        if (ch1 == '_') ch1 = '-';
        if (ch2 == '_') ch2 = '-';

        if (ch1 == '-' || ch2 == '-')
        {
            if (ch1 == '-')
            {
                ++it1;
                continue;
            }
            if (ch2 == '-')
            {
                ++it2;
                continue;
            }
        }
        else
        {
            return false;
        }
    }
    return it1 == str1.end() && it2 == std::end(str2);
}
}    // namespace Stencil::CLI

namespace Stencil
{

struct ProtocolCLI
{
    using InType  = CLI::ArgsIterator<std::string_view>;
    using OutType = std::vector<std::string>;
};

template <typename T>
concept ConceptHasProtocolCLI = Stencil::CLI::IsSpecialized<Stencil::SerDes<T, ProtocolCLI>>::value;

template <ConceptVariant T> struct SerDes<T, ProtocolCLI>
{
    template <typename TArg> static auto Write(CLI::ArgsIterator<TArg>& ctx, T const& obj)
    {
        VisitorForVariant<T>::VisitActiveAlternative(obj, [&](auto const& k, auto const& v) {
            using TKey = std::remove_cvref_t<decltype(k)>;
            using TVal = std::remove_cvref_t<decltype(v)>;

            SerDes<TKey, ProtocolCLI>::Write(ctx, k);
            SerDes<TVal, ProtocolCLI>::Write(ctx, v);
        });
    }

    template <typename TArg> static void GenerateHelp(void* obj, CLI::ArgsIterator<TArg>& ctx) { TODO("Not Implemented"); }
    template <typename TArg> static auto Read(T& obj, CLI::ArgsIterator<TArg>& ctx)
    {
        auto autoPop       = ctx.AutoPopOnReturn(CLI::ValType::Variant, &obj, &GenerateHelp);
        auto [type, token] = ctx.Peek();
        bool done          = false;
        // no optval allowed
        // TODO : add to stack context
        VisitorForVariant<T>::VisitAlternatives(obj, [&](auto const& key, auto& val) {
            std::stringstream ss;
            SerDes<std::remove_cvref_t<decltype(key)>, ProtocolString>::Write(ss, key);
            // Has to be a boolean
            if (!CLI::AreEqual(ss.str(), token)) { return; }
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(val)>, std::monostate>) { return; }
            else
            {
                done = true;
                obj  = val;
            }
        });
        if (!done) { return; }
        ctx.MoveNext();
        // TODO : add to stack context
        VisitorForVariant<T>::VisitActiveAlternative(obj, [&](auto, auto& val) {    //
            SerDes<std::remove_cvref_t<decltype(val)>, ProtocolCLI>::Read(val, ctx);
        });
        // Once we complete processing the variant. return immediately. Dont process any more args
    }
};

inline std::string Normalize(std::string_view const& str)
{
    std::stringstream ss;
    bool              first = true;
    bool              last  = false;
    for (auto ch : str)
    {
        if (std::isupper(ch) != 0)
        {
            if (first || last) { ss << static_cast<char>(std::tolower(ch)); }
            else
            {
                ss << '-' << static_cast<char>(std::tolower(ch));
                last = true;
            }
        }
        else
        {
            ch = ch == '_' ? '-' : ch;
            ss << ch;
            last = false;
        }
        first = false;
    }
    return ss.str();
};

template <typename T>
concept ConceptNamedTupleNotVariant = ConceptNamedTuple<T> && !ConceptVariant<T>;

template <Stencil::ConceptNamedTupleNotVariant T> struct SerDes<T, ProtocolCLI>
{

    template <typename TArg> static auto Write(CLI::ArgsIterator<TArg>& ctx, T const& obj)
    {
        if constexpr (ConceptNamedTuple<T>)
        {
            Visitor<T>::VisitAll(obj, [&](auto const& k, auto const& v) { WriteForNamedTupleKeyValue_(k, v, obj, ctx); });
            ctx.push_back("-");
        }
        else
        {
            TODO("IndexableWithDynamicKeys");
        }
    }

    private:
    template <typename TArg> static void GenerateHelp_(void* /* obj */, CLI::ArgsIterator<TArg>& /* ctx */) { TODO("Not Implemented"); }

    SUPPRESS_WARNINGS_START
    SUPPRESS_CLANG_WARNING("-Wlifetime-safety-invalidation")
    template <typename TKey, typename TVal, typename TObj, typename TArg>
    static void WriteForNamedTupleKeyValue_(TKey const& k, TVal const& v, TObj const& /*obj*/, CLI::ArgsIterator<TArg>& ctx)
    {
        if constexpr (CLI::ConceptHasProtocolString<TVal>)
        {
            std::stringstream ss;
            fmt::print(ss, "--");
            std::stringstream ss1;
            SerDes<TKey, ProtocolString>::Write(ss1, k);
            fmt::print(ss, "{}", Normalize(ss1.str()));
            fmt::print(ss, "=");
            SerDes<TVal, ProtocolString>::Write(ss, v);
            ctx.push_back(ss.str());
            return;
        }
        else if constexpr (ConceptIndexable<TVal> || ConceptVariant<TVal>)
        {
            std::stringstream ss;
            SerDes<TKey, ProtocolString>::Write(ss, k);
            ctx.push_back(ss.str());
            SerDes<TVal, ProtocolCLI>::Write(ctx, v);
            return;
        }
        else if constexpr (ConceptIterable<TVal>)
        {
            int               type = -1;
            std::stringstream ss;

            Visitor<TVal>::VisitAll(v, [&](auto, auto& v1) {
                if constexpr (CLI::ConceptHasProtocolString<std::remove_cvref_t<decltype(v1)>>)
                {
                    // Iterable of Values. Use shorthand
                    if (type != -1 && type != 0) throw std::logic_error("Iterable of mixed types unsupported");
                    if (type == -1)
                    {
                        fmt::print(ss, "--");
                        SerDes<TKey, ProtocolString>::Write(ss, k);
                        fmt::print(ss, "=");
                    }
                    else
                    {
                        fmt::print(ss, ",");
                    }
                    type = 0;
                    SerDes<std::remove_cvref_t<decltype(v1)>, ProtocolString>::Write(ss, v1);
                }
                else
                {
                    if (type != -1 && type != 1) throw std::logic_error("Iterable of mixed types unsupported");
                    // For Iterable of Iterable and Iterable of Indexables.
                    // Just use the recursive Iterable
                    if (type == -1)
                    {
                        SerDes<std::remove_cvref_t<decltype(k)>, ProtocolString>::Write(ss, k);
                        ctx.push_back(ss.str());
                    }

                    SerDes<std::remove_cvref_t<decltype(v1)>, ProtocolCLI>::Write(ctx, v1);
                    type = 1;
                }
            });
            if (type == 0) ctx.push_back(ss.str());
            if (type != -1) ctx.push_back("-");
            return;
        }
        else
        {
            // std::string str = typeid(TVal).name();
            TODO("Unknown");
        }
    }
    SUPPRESS_WARNINGS_END

    [[noreturn]] static void Error_() { throw std::logic_error("Unsupported type"); }

    static bool IsBooleanValue_(std::string_view const& value, bool& boolval)
    {
        if (value == "1" || value == "on" || value == "On" || value == "ON" || value == "true" || value == "True" || value == "TRUE"
            || value == "y" || value == "yes" || value == "Yes" || value == "YES")
        {
            boolval = true;
            return true;
        }
        if (value == "0" || value == "off" || value == "Off" || value == "OFF" || value == "false" || value == "False" || value == "FALSE"
            || value == "n" || value == "no" || value == "NO" || value == "No")
        {
            boolval = false;
            return true;
        }

        return false;
    }

    public:
    template <typename TArg> static auto Read(T& obj, CLI::ArgsIterator<TArg>& ctx)
    {
        // std::unordered_map<void*, std::unique_ptr<IterableValuesVisitors>> iterableVistors;
        auto   autoPop  = ctx.AutoPopOnReturn(CLI::ValType::Indexable, &obj, &GenerateHelp_);
        size_t stackpos = ctx.StackPos();
        while (ctx.Valid(stackpos))
        {
            bool done          = false;
            auto [type, token] = ctx.Peek();
            if (type == CLI::TokenType::Invalid) { return; }
            if (type == CLI::TokenType::Positional)
            {
                auto positionalarg = ctx.CurrentStackItem().positionalarg;
                // TODO : add to stack context
                // Allow struct field assignment by name opt value instead of --opt=value
                Visitor<T>::VisitAll(obj, [&](auto const& key, auto& val) {
                    if (done) return;
                    std::stringstream ss;
                    SerDes<std::remove_cvref_t<decltype(key)>, ProtocolString>::Write(ss, key);
                    // Has to be a boolean
                    if (!CLI::AreEqual(ss.str(), token)) { return; }
                    done = true;
                    ctx.MoveNext();
                    // Just step into the named tuple for the given key and process the rest
                    SerDes<std::remove_cvref_t<decltype(val)>, ProtocolCLI>::Read(val, ctx);
                });
                // Fallback to positional arg
                if (!done)
                {
                    size_t curposarg = 0;
                    Visitor<T>::VisitAll(obj, [&](auto const& key, auto& val) {
                        using ValType = std::remove_cvref_t<decltype(val)>;
                        if (done) return;
                        if (Stencil::TypeTraitsForIndexable<T>::HasDefaultValueForKey(obj, key)) { return; }
                        if ((curposarg++) != positionalarg) { return; }
                        SerDes<ValType, ProtocolCLI>::Read(val, ctx);
                        done = true;
                    });
                }
                // Time to pop back up
                if (!done) { return; }
            }
            else if (type == CLI::TokenType::LongOpt)
            {
                if (token.starts_with("no-"))
                {
                    Visitor<T>::VisitAll(obj, [&](auto const& key, auto& val) {
                        std::stringstream ss;
                        SerDes<std::remove_cvref_t<decltype(key)>, ProtocolString>::Write(ss, key);
                        if (!CLI::AreEqual(ss.str(), token.substr(3))) { return; }
                        if constexpr (std::is_same_v<decltype(val), bool&>)
                        {
                            done = true;
                            val  = false;
                            ctx.MoveNext();
                        }
                        // else { throw std::invalid_argument("arg --no-<name> passed when field <name> is not bool")}
                    });
                }
                if (done) continue;
                Visitor<T>::VisitAll(obj, [&](auto const& key, auto& val) {
                    std::stringstream ss;
                    SerDes<std::remove_cvref_t<decltype(key)>, ProtocolString>::Write(ss, key);
                    if (!CLI::AreEqual(ss.str(), token)) { return; }
                    if constexpr (std::is_same_v<decltype(val), bool&>)
                    {
                        done = true;
                        val  = true;
                        if (auto [type, nexttoken] = ctx.MoveNext(); type != CLI::TokenType::Invalid)
                        {
                            if (IsBooleanValue_(nexttoken, val)) { ctx.MoveNext(); }
                        }
                        return;
                    }
                    ctx.MoveNext();
                    SerDes<std::remove_cvref_t<decltype(val)>, ProtocolCLI>::Read(val, ctx);
                });
            }
            else
            {
                throw std::logic_error(
                    fmt::format("Unknown type : {} for argument: {}. Possibly not implemented", typeid(T).name(), token));
            }
        }
    }
};

template <Stencil::ConceptPreferIterable T> struct SerDes<T, ProtocolCLI>
{
    template <typename TArg> static auto Write(CLI::ArgsIterator<TArg>& ctx, T const& obj)
    {
        Visitor<T>::VisitAll(obj, [&](auto, auto& v) {
            SerDes<std::remove_cvref_t<decltype(v)>, ProtocolCLI>::Write(ctx, v);
            ctx.push_back("-");
        });
    }

    template <typename TArg> static auto Read(T& obj, CLI::ArgsIterator<TArg>& ctx)
    {
        typename Visitor<T>::Iterator it;
        Visitor<T>::IteratorBegin(it, obj);
        auto stackpos = ctx.StackPos();
        while (ctx.Valid(stackpos))
        {
            auto [type, token] = ctx.MoveNext();
            if (type == CLI::TokenType::Invalid) { return; }
            Visitor<T>::IteratorMoveNext(it, obj);
            if (!Visitor<T>::IteratorValid(it, obj)) throw std::runtime_error("Cannot Visit Next Item on the iterable");
            Visitor<T>::Visit(it, obj, [&](auto& val) { SerDes<std::remove_cvref_t<decltype(val)>, ProtocolCLI>::Read(val, ctx); });
        }
    }
};

template <Stencil::ConceptPrimitive T> struct SerDes<T, ProtocolCLI>
{
    template <typename TArg> static void GenerateHelp(void* /* obj */, CLI::ArgsIterator<TArg>& /* ctx */) { TODO("Not implemented"); }

    template <typename TArg> static auto Write(CLI::ArgsIterator<TArg>& ctx, T const& obj)
    {
        std::stringstream ss;
        SerDes<T, ProtocolString>::Write(ss, obj);
        ctx.push_back(ss.str());
    }

    template <typename TArg> static auto Read(T& obj, CLI::ArgsIterator<TArg>& ctx)
    {
        auto popCtx        = ctx.AutoPopOnReturn(CLI::ValType::Primitive, &obj, &GenerateHelp);
        auto [type, token] = ctx.Peek();
        if (type == CLI::TokenType::Invalid) { return; }
        assert(type == CLI::TokenType::OptVal || type == CLI::TokenType::Positional);
        if constexpr (CLI::ConceptHasProtocolString<T>) { SerDes<T, ProtocolString>::Read(obj, token); }
        else
        {
            throw std::logic_error(fmt::format("Cannot Convert from string:{} -> {}", typeid(T).name(), token));
        }
        ctx.MoveNext();
    }
};

template <typename T>
concept ConceptIndexableNotNamedTupleNotVariant = ConceptIndexable<T> && !ConceptNamedTuple<T> && !ConceptVariant<T>;

template <Stencil::ConceptIndexableNotNamedTupleNotVariant T> struct SerDes<T, ProtocolCLI>
{
    template <typename TArg> [[noreturn]] static auto Write(CLI::ArgsIterator<TArg>& /* ctx */, T const& /* obj */)
    { TODO("Not implemented"); }
    template <typename TArg> [[noreturn]] static auto Read(T& /* obj */, CLI::ArgsIterator<TArg>& /* ctx */) { TODO("Not implemented"); }
};

template <size_t N>
    requires(N <= 4)
struct SerDes<std::array<uint16_t, N>, ProtocolCLI>
{
    using TObj = std::array<uint16_t, N>;

    template <typename TArg> static auto Write(CLI::ArgsIterator<TArg>& ctx, TObj const& obj)
    {
        std::stringstream ss;
        SerDes<TObj, ProtocolString>::Write(ss, obj);
        ctx.push_back(ss.str());
    }

    template <typename TArg> [[noreturn]] static auto Read(TObj& /*obj*/, CLI::ArgsIterator<TArg>& /*ctx*/) { TODO(""); }
};
}    // namespace Stencil

namespace Stencil::CLI
{
template <typename T, typename TInCtx> inline auto Parse(CLI::ArgsIterator<TInCtx> argsIt)
{
    struct ParseResult
    {
        T    obj{};
        bool helpRequested = false;
        bool success       = true;
    } parseResult;

    while (!argsIt.Finished())
    {
        Stencil::SerDes<T, ProtocolCLI>::Read(parseResult.obj, argsIt);
        if (argsIt.Help())
        {
            parseResult.helpRequested = true;
            parseResult.success       = false;
            return parseResult;
        }
    }
    return parseResult;
}
SUPPRESS_WARNINGS_END

template <typename T> inline auto Parse(int argc, char const* const* const argv)
{ return Parse<T>(CLI::ArgsIterator<ArgcArgv>(CLI::ArgcArgv{.argc = argc, .argv = argv})); }

template <typename T, typename TStrArr> inline auto Parse(TStrArr const& args)
{ return Parse<T>(CLI::ArgsIterator<SpanStr<TStrArr>>(CLI::SpanStr<TStrArr>{&args})); }
SUPPRESS_WARNINGS_END
template <typename T> inline std::vector<std::string> Stringify(T const& obj)
{
    std::vector<std::string> args;
    Stencil::SerDes<T, ProtocolCLI>::Write(args, obj);
    return args;
}

struct Table
{
    struct ColumnSpan
    {
        size_t      column  = 0;
        size_t      colspan = 0;
        std::string text;
    };

    struct Row
    { std::vector<ColumnSpan> columns; };

    std::vector<Row> rows;

    void AddRow() { rows.emplace_back(); }

    void AddColumn(size_t col, size_t span, std::string_view const& text)
    {
        ColumnSpan col1{.column = col, .colspan = span, .text = std::string(text)};
        rows.back().columns.push_back(std::move(col1));
    }

    void AddTable(size_t colindx, size_t span, Table const& table)
    {
        auto lines = table.PrintAsLines();
        for (auto& l : lines) { AddRowColumn(colindx, span, l); }
    }

    void AddRowColumn(size_t col, size_t span, std::string_view const& text)
    {
        AddRow();
        AddColumn(col, span, text);
    }

    private:
    [[nodiscard]] static size_t FindColumnWidth_(ColumnSpan const& col) { return static_cast<size_t>(col.text.length() + 4u); }

    static void PrintColumnTextToBuffer_(char* buffer, size_t /*available*/, ColumnSpan const& col)
    {
        if (col.text.empty()) return;
        std::ranges::copy(col.text, buffer);
    }

    [[nodiscard]] size_t FindTableWidth_() const
    {
        size_t width = 0;
        for (auto& colwidth : FindColumnWidths_()) { width += colwidth; }
        return width;
    }

    [[nodiscard]] std::vector<size_t> FindColumnWidths_() const
    {
        std::vector<size_t> columnwidths;
        for (auto const& row : rows)
        {
            for (auto const& col : row.columns)
            {
                if (columnwidths.size() <= col.column) { columnwidths.resize(col.column + 1, 0); }
                if (col.colspan == 0)
                {
                    auto neededwidth         = FindColumnWidth_(col);
                    columnwidths[col.column] = std::max(columnwidths[col.column], neededwidth);
                }
            }
        }

        for (auto const& row : rows)
        {
            for (auto const& col : row.columns)
            {
                auto farright    = std::min(static_cast<size_t>(col.colspan) + col.column, columnwidths.size() - 1);
                auto neededwidth = FindColumnWidth_(col);
                auto remaining   = neededwidth;
                for (size_t i = col.column; i < farright && remaining > columnwidths[i]; i++) { remaining -= columnwidths[i]; }
                columnwidths[farright] = std::max(columnwidths[farright], remaining);
            }
        }

        return columnwidths;
    }

    public:
    [[nodiscard]] std::vector<std::string> PrintAsLines() const
    {
        auto                widths = FindColumnWidths_();
        std::vector<size_t> offsets{0};
        offsets.reserve(widths.size());
        size_t bufferwidth = 1;
        for (auto const width : widths)
        {
            bufferwidth += width;
            offsets.push_back(bufferwidth - 1);
        }
        if (bufferwidth == 1) return {};

        std::unique_ptr<char[]>  buffer(new char[bufferwidth]());
        std::vector<std::string> lines;
        for (auto const& row : rows)
        {
            std::fill(buffer.get(), buffer.get() + bufferwidth, ' ');
            buffer[bufferwidth - 1] = 0;
            for (auto const& col : row.columns)
            {
                auto offset = offsets[col.column];
                PrintColumnTextToBuffer_(&buffer[offset], bufferwidth - offset, col);
            }
            lines.emplace_back(buffer.get());
        }
        return lines;
    }
};

template <typename T> inline auto GenerateHelp(T const& obj, Table& table)
{

    if constexpr (ConceptVariant<T>)
    {
        if (VisitorForVariant<T>::IsMonostate(obj))
        {
            table.AddRowColumn(0, 255, "Description:");
            table.AddRowColumn(0, 255, fmt::format("{}", Stencil::Attribute<Stencil::AttributeType::Description, T>::Value()));
            table.AddRowColumn(0, 255, "");
            table.AddRowColumn(0, 255, "List of available options:");

            VisitorForVariant<T>::VisitAlternatives(obj, [&](auto const& k, auto const& v) {
                using KeyType = std::remove_cvref_t<decltype(k)>;
                using ValType = std::remove_cvref_t<decltype(v)>;
                std::stringstream ss;
                SerDes<KeyType, ProtocolString>::Write(ss, k);
                table.AddRowColumn(0, 0, ss.str());
                table.AddColumn(1, 255, fmt::format("{}", Stencil::Attribute<Stencil::AttributeType::Description, ValType>::Value()));
            });
        }
        else
        {
            VisitorForVariant<T>::VisitActiveAlternative(obj, [&](auto, auto& v) { GenerateHelp(v, table); });
        }
        return;
    }
    // TODO: Shortswitch
    // But what about indexables like unordered_map
    else if constexpr (ConceptNamedTuple<T>)
    {
        table.AddRowColumn(0, 0, "Usage:");
        size_t col = 1;
        Visitor<T>::VisitAll(obj, [&](auto k, auto&) {
            if (Stencil::TypeTraitsForIndexable<T>::HasDefaultValueForKey(obj, k)) { return; }
            std::stringstream ss;
            SerDes<std::remove_cvref_t<decltype(k)>, ProtocolString>::Write(ss, k);
            table.AddColumn(col++, 0, fmt::format("<{}>", Normalize(ss.str())));
        });

        table.AddRowColumn(0, 0, "Description:");
        table.AddRowColumn(0, 255, Stencil::Attribute<Stencil::AttributeType::Description, T>::Value());

        Visitor<T>::VisitAll(obj, [&](auto k, auto& /* v */) {
            using KeyType = std::remove_cvref_t<decltype(k)>;
            if (Stencil::TypeTraitsForIndexable<T>::HasDefaultValueForKey(obj, k)) { return; }
            std::stringstream ss;
            SerDes<std::remove_cvref_t<decltype(k)>, ProtocolString>::Write(ss, k);
            table.AddRowColumn(0, 0, fmt::format("<{}>", Normalize(ss.str())));
            table.AddColumn(1, 255, fmt::format("{}", Stencil::Attribute<Stencil::AttributeType::Description, KeyType>::Value()));
        });

        Visitor<T>::VisitAll(obj, [&](auto k, auto& /* v */) {
            using KeyType = std::remove_cvref_t<decltype(k)>;
            if (!Stencil::TypeTraitsForIndexable<T>::HasDefaultValueForKey(obj, k)) { return; }
            std::stringstream ss;
            SerDes<std::remove_cvref_t<decltype(k)>, ProtocolString>::Write(ss, k);
            table.AddRowColumn(0, 255, fmt::format("--{}", Normalize(ss.str())));
            table.AddColumn(1, 255, fmt::format("{}", Stencil::Attribute<Stencil::AttributeType::Description, KeyType>::Value()));
        });
    }
}

template <typename T> inline auto GenerateHelp(T const& obj)
{
    std::vector<std::string> args;
    std::unique_ptr<Table>   table = std::make_unique<Table>();
    GenerateHelp(obj, *table);
    return table->PrintAsLines();
}
template <typename T> inline void ArgsIterator<T>::GenerateHelp()
{}

}    // namespace Stencil::CLI
// NOLINTEND(readability-magic-numbers, cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays)

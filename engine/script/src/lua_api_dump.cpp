#include <irreden/script/lua_script.hpp>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace IRScript {
namespace {

constexpr char kPathSeparator = '\x1f';
constexpr std::string_view kGlobalTableKey = "_G";
constexpr std::string_view kUsertypeNameKey = "__name";

enum class NodeKind {
    BOOLEAN,
    ENUM,
    FUNCTION,
    INTEGER,
    NUMBER,
    STRING,
    TABLE,
    USERTYPE,
};

struct ApiNode {
    NodeKind kind_ = NodeKind::TABLE;
    std::map<std::string, ApiNode> members_;
    std::map<std::string, lua_Integer> enumMembers_;
    std::vector<std::string> usertypeMembers_;
};

std::string_view nodeKindName(NodeKind kind) {
    switch (kind) {
    case NodeKind::BOOLEAN:
        return "boolean";
    case NodeKind::ENUM:
        return "enum";
    case NodeKind::FUNCTION:
        return "function";
    case NodeKind::INTEGER:
        return "integer";
    case NodeKind::NUMBER:
        return "number";
    case NodeKind::STRING:
        return "string";
    case NodeKind::TABLE:
        return "table";
    case NodeKind::USERTYPE:
        return "usertype";
    }
    throw std::logic_error{"Unknown Lua API node kind"};
}

std::string childPath(const std::string &parent, std::string_view key) {
    if (parent.empty()) {
        return std::string{key};
    }
    return parent + kPathSeparator + std::string{key};
}

std::string jsonString(std::string_view value) {
    std::ostringstream out;
    out << '"';
    for (const unsigned char c : value) {
        switch (c) {
        case '"':
            out << "\\\"";
            break;
        case '\\':
            out << "\\\\";
            break;
        case '\b':
            out << "\\b";
            break;
        case '\f':
            out << "\\f";
            break;
        case '\n':
            out << "\\n";
            break;
        case '\r':
            out << "\\r";
            break;
        case '\t':
            out << "\\t";
            break;
        default:
            if (c < 0x20) {
                out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c)
                    << std::dec;
            } else {
                out << static_cast<char>(c);
            }
        }
    }
    out << '"';
    return out.str();
}

std::vector<std::string> stringKeys(lua_State *state, int tableIndex) {
    const int absoluteIndex = lua_absindex(state, tableIndex);
    std::vector<std::string> keys;
    lua_pushnil(state);
    while (lua_next(state, absoluteIndex) != 0) {
        if (lua_type(state, -2) == LUA_TSTRING) {
            std::size_t size = 0;
            const char *key = lua_tolstring(state, -2, &size);
            keys.emplace_back(key, size);
        }
        lua_pop(state, 1);
    }
    std::sort(keys.begin(), keys.end());
    return keys;
}

bool readEnum(lua_State *state, int tableIndex, ApiNode &node) {
    if (!stringKeys(state, tableIndex).empty() || lua_getmetatable(state, tableIndex) == 0) {
        return false;
    }
    lua_getfield(state, -1, "__index");
    if (!lua_istable(state, -1)) {
        lua_pop(state, 2);
        return false;
    }

    const int indexTable = lua_gettop(state);
    for (const std::string &key : stringKeys(state, indexTable)) {
        lua_getfield(state, indexTable, key.c_str());
        if (!lua_isnumber(state, -1)) {
            lua_pop(state, 3);
            return false;
        }
        node.enumMembers_.emplace(key, lua_tointeger(state, -1));
        lua_pop(state, 1);
    }
    lua_pop(state, 2);
    if (node.enumMembers_.empty()) {
        return false;
    }
    node.kind_ = NodeKind::ENUM;
    return true;
}

std::optional<ApiNode> readNode(
    lua_State *state,
    int valueIndex,
    const std::string &path,
    const std::unordered_set<std::string> &baseline,
    const std::map<std::string, std::function<std::vector<std::string>(lua_State *)>> &usertypes,
    std::set<const void *> &visited
) {
    const int type = lua_type(state, valueIndex);
    const bool existed = baseline.contains(path);
    if (type != LUA_TTABLE && existed) {
        return std::nullopt;
    }

    ApiNode node;
    switch (type) {
    case LUA_TFUNCTION:
        node.kind_ = NodeKind::FUNCTION;
        return node;
    case LUA_TBOOLEAN:
        node.kind_ = NodeKind::BOOLEAN;
        return node;
    case LUA_TSTRING:
        node.kind_ = NodeKind::STRING;
        return node;
    case LUA_TNUMBER:
        node.kind_ = lua_tonumber(state, valueIndex) == lua_tointeger(state, valueIndex)
                         ? NodeKind::INTEGER
                         : NodeKind::NUMBER;
        return node;
    case LUA_TTABLE:
        break;
    default:
        return std::nullopt;
    }

    if (auto it = usertypes.find(path); it != usertypes.end()) {
        node.kind_ = NodeKind::USERTYPE;
        node.usertypeMembers_ = it->second(state);
        std::erase_if(node.usertypeMembers_, [](const std::string &member) {
            return member.starts_with("__");
        });
        std::sort(node.usertypeMembers_.begin(), node.usertypeMembers_.end());
        node.usertypeMembers_.erase(
            std::unique(node.usertypeMembers_.begin(), node.usertypeMembers_.end()),
            node.usertypeMembers_.end()
        );
        return node;
    }

    for (const std::string &key : stringKeys(state, valueIndex)) {
        if (key == kUsertypeNameKey) {
            throw std::runtime_error{"Lua usertype has no metadata recorder: " + path};
        }
    }

    if (!existed && readEnum(state, valueIndex, node)) {
        return node;
    }

    const void *identity = lua_topointer(state, valueIndex);
    if (!visited.insert(identity).second) {
        return std::nullopt;
    }
    const int absoluteIndex = lua_absindex(state, valueIndex);
    for (const std::string &key : stringKeys(state, absoluteIndex)) {
        if (path.empty() && key == kGlobalTableKey) {
            continue;
        }
        lua_getfield(state, absoluteIndex, key.c_str());
        const std::string memberPath = childPath(path, key);
        if (auto member = readNode(state, -1, memberPath, baseline, usertypes, visited)) {
            node.members_.emplace(key, std::move(*member));
        }
        lua_pop(state, 1);
    }
    visited.erase(identity);
    if (node.members_.empty()) {
        return std::nullopt;
    }
    node.kind_ = NodeKind::TABLE;
    return node;
}

void writeNode(std::ostream &out, const ApiNode &node, int indent) {
    const std::string padding(static_cast<std::size_t>(indent), ' ');
    out << "{\n" << padding << "  \"kind\": " << jsonString(nodeKindName(node.kind_));
    if (node.kind_ == NodeKind::TABLE) {
        out << ",\n" << padding << "  \"members\": {";
        bool first = true;
        for (const auto &[name, member] : node.members_) {
            out << (first ? "\n" : ",\n") << padding << "    " << jsonString(name) << ": ";
            writeNode(out, member, indent + 4);
            first = false;
        }
        out << (first ? "" : "\n" + padding + "  ") << "}";
    } else if (node.kind_ == NodeKind::ENUM) {
        out << ",\n" << padding << "  \"members\": {";
        bool first = true;
        for (const auto &[name, value] : node.enumMembers_) {
            out << (first ? "\n" : ",\n") << padding << "    " << jsonString(name) << ": " << value;
            first = false;
        }
        out << "\n" << padding << "  }";
    } else if (node.kind_ == NodeKind::USERTYPE) {
        out << ",\n" << padding << "  \"members\": [";
        for (std::size_t i = 0; i < node.usertypeMembers_.size(); ++i) {
            out << (i == 0 ? "" : ", ") << jsonString(node.usertypeMembers_[i]);
        }
        out << "]";
    }
    out << "\n" << padding << "}";
}

void capturePaths(
    lua_State *state,
    int tableIndex,
    const std::string &path,
    std::unordered_set<std::string> &paths,
    std::set<const void *> &visited
) {
    const void *identity = lua_topointer(state, tableIndex);
    if (!visited.insert(identity).second) {
        return;
    }
    const int absoluteIndex = lua_absindex(state, tableIndex);
    for (const std::string &key : stringKeys(state, absoluteIndex)) {
        if (path.empty() && key == kGlobalTableKey) {
            continue;
        }
        const std::string memberPath = childPath(path, key);
        paths.insert(memberPath);
        lua_getfield(state, absoluteIndex, key.c_str());
        if (lua_istable(state, -1)) {
            capturePaths(state, -1, memberPath, paths, visited);
        }
        lua_pop(state, 1);
    }
    visited.erase(identity);
}

} // namespace

void LuaScript::captureApiBaseline() {
    std::set<const void *> visited;
    lua_State *state = m_lua.lua_state();
    sol::stack::push(state, m_lua.globals());
    capturePaths(state, -1, "", m_luaApiBaselinePaths, visited);
    lua_pop(state, 1);
}

void LuaScript::writeApiDump(const std::filesystem::path &path) {
    std::set<const void *> visited;
    lua_State *state = m_lua.lua_state();
    sol::stack::push(state, m_lua.globals());
    auto root =
        readNode(state, -1, "", m_luaApiBaselinePaths, m_usertypeMemberEnumerators, visited);
    lua_pop(state, 1);
    IR_ASSERT(root.has_value(), "Lua API dump found no bound globals");

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error{"Unable to open Lua API dump: " + path.string()};
    }
    out << "{\n  \"schema\": 1,\n  \"globals\": ";
    writeNode(out, *root, 2);
    out << "\n}\n";
    if (!out) {
        throw std::runtime_error{"Unable to write Lua API dump: " + path.string()};
    }
}

} // namespace IRScript

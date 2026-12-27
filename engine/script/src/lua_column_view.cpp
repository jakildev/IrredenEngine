#include <irreden/script/lua_archetype_view.hpp>

#include <irreden/ir_math.hpp>
#include <irreden/script/ir_script_utils.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <tuple>
#include <type_traits>

namespace IRScript {

namespace {

// The view a tick body receives for a C++ column: an empty table whose methods
// find its state by identity, so no pointer is reachable from a script. LuaJIT
// compiles the FFI loads and stores inline, which a call into C++ prevents.
//
// `getField` / `setField` address a cell only after every check passed;
// anything else goes to `column.readField` / `column.writeField`, which own the
// error messages and the fields that are not a float, an int32 or a bool.
constexpr const char *kColumnViewSource = R"lua(
local ffi, column, FLOAT, INT32, BOOL, INT32_MIN, INT32_MAX = ...
local cast, floor, type, error, pcall = ffi.cast, math.floor, type, error, pcall
local columnAt, columnSetAt = column.at, column.setAt
local floatCell = ffi.typeof('float *')
local int32Cell = ffi.typeof('int32_t *')
local boolCell = ffi.typeof('bool *')
local firstRowSlot = ffi.typeof('uint8_t *const *')
local liveRowCount = ffi.typeof('const int32_t *')

-- view -> state while its tick runs
local states = {}
-- component id -> { stride, fields = { name -> { scalar, offset } }, shapes }
local layouts = {}
-- A userdata read through a property can point into the row it came from.
local rowOfValue = setmetatable({}, { __mode = 'k' })

local view = {}
local viewMeta = { __index = view, __metatable = false }

local function stateOf(self)
    local state = states[self]
    if not state then
        error('a column view is valid only during the tick that received it', 3)
    end
    return state
end

-- `liveRows` falls below `rows` when the tick itself moves an entity away.
local function holdsRow(state, row)
    return type(row) == 'number' and row >= 0 and row < state.rows
        and row < state.liveRows[0] and floor(row) == row
end

local function member(row, name)
    return row[name]
end

local function assign(row, name, value)
    row[name] = value
end

-- What a name without a scalar cell reads as: 'function', 'table', another Lua
-- type, or for a table of x, y[, z[, w]] numbers how many there are.
local function shapeOf(state, row, name)
    local shape = state.shapes[name]
    if shape == nil then
        local ok, value = pcall(member, columnAt(state.column, row), name)
        shape = ok and type(value) or 'nil'
        if shape == 'table' and type(value.x) == 'number' and type(value.y) == 'number' then
            shape = type(value.z) ~= 'number' and 2 or type(value.w) ~= 'number' and 3 or 4
        end
        -- An optional property can read as something else later.
        if shape ~= 'nil' then
            state.shapes[name] = shape
        end
    end
    return shape
end

-- sol2 ignores an assignment to a name bound as a method, and a property's
-- setter may turn a value of the wrong type into a default, so both are refused
-- before the write. Only an optional property holds nil, and one that is set
-- reads like any other, so nil is tried on a copy of the row first.
local function requireAssignable(state, row, name, value)
    local shape = shapeOf(state, row, name)
    if shape == 'function' then
        error("setField: '" .. name .. "' is a method, not a field", 3)
    elseif type(shape) == 'number' then
        column.requireVector(value, name, shape)
        return
    end
    local given = type(value)
    local fits
    if shape == 'table' or shape == 'userdata' then
        fits = given == 'table' or given == 'userdata'
    else
        fits = given == shape or shape == 'nil'
        if given == 'nil' then
            local copy = column.copyRow(state.column, row)
            fits = pcall(assign, copy, name, nil) and copy[name] == nil
        end
    end
    if not fits then
        error("setField: field '" .. name .. "' takes a " .. shape .. ", got a " .. given, 3)
    end
end

local function readOtherField(state, row, name)
    local done, value = column.readField(state.column, row, name)
    if done then
        return value
    end
    if shapeOf(state, row, name) == 'function' then
        error("getField: '" .. name .. "' is a method, not a field", 2)
    end
    value = columnAt(state.column, row)[name]
    if type(value) == 'userdata' then
        local copy = column.copyRow(state.column, row)
        value = copy[name]
        rowOfValue[value] = copy
    end
    return value
end

function view:getField(row, name)
    local state = stateOf(self)
    local field = state.fields[name]
    if field and holdsRow(state, row) then
        local cell = state.firstRow[0] + (row * state.stride + field.offset)
        local scalar = field.scalar
        if scalar == FLOAT then
            return cast(floatCell, cell)[0]
        elseif scalar == INT32 then
            return cast(int32Cell, cell)[0]
        end
        return cast(boolCell, cell)[0]
    end
    return readOtherField(state, row, name)
end

function view:setField(row, name, value)
    local state = stateOf(self)
    local field = state.fields[name]
    if field and state.writable and holdsRow(state, row) then
        local cell = state.firstRow[0] + (row * state.stride + field.offset)
        local scalar = field.scalar
        if scalar == FLOAT then
            if type(value) == 'number' then
                cast(floatCell, cell)[0] = value
                return
            end
        elseif scalar == INT32 then
            if type(value) == 'number' and value >= INT32_MIN and value <= INT32_MAX
                and floor(value) == value then
                cast(int32Cell, cell)[0] = value
                return
            end
        elseif type(value) == 'boolean' then
            cast(boolCell, cell)[0] = value
            return
        end
    end
    if not column.writeField(state.column, row, name, value) then
        requireAssignable(state, row, name, value)
        columnAt(state.column, row)[name] = value
    end
end

function view:at(row)
    return columnAt((states[self] or stateOf(self)).column, row)
end

function view:setAt(row, value)
    columnSetAt((states[self] or stateOf(self)).column, row, value)
end

function view:getElem(...)
    return column.getElem(stateOf(self).column, ...)
end

function view:setElem(...)
    column.setElem(stateOf(self).column, ...)
end

function view:length()
    return stateOf(self).rows
end

local function open(columnView, componentId, rows, liveRows, writable)
    local layout = layouts[componentId]
    if not layout then
        layout = column.layout(columnView)
        layout.shapes = {}
        -- An empty column has no row to measure the offsets on.
        if rows > 0 then
            layouts[componentId] = layout
        end
    end
    local self = setmetatable({}, viewMeta)
    states[self] = {
        column = columnView,
        fields = layout.fields,
        shapes = layout.shapes,
        stride = layout.stride,
        firstRow = cast(firstRowSlot, column.firstRowSlot(columnView)),
        rows = rows,
        liveRows = cast(liveRowCount, liveRows),
        writable = writable,
    }
    return self
end

local function close(self)
    states[self] = nil
end

return open, close, view.getField, view.setField
)lua";

template <typename Result> Result requireValid(sol::protected_function_result result) {
    if (!result.valid()) {
        throw sol::error{result};
    }
    return result.get<Result>();
}

// LuaJIT's FFI library without a trace of it for scripts: opening it leaves the
// module in `package.loaded`, where `require("ffi")` would find it.
sol::table openPrivateFfi(sol::state_view lua) {
    lua_State *state = lua.lua_state();
    lua_pushcfunction(state, luaopen_ffi);
    lua_call(state, 0, 1);
    const sol::table ffi = sol::stack::pop<sol::table>(state);
    lua["package"]["loaded"]["ffi"] = sol::lua_nil;
    return ffi;
}

std::string describeValue(const sol::object &value) {
    if (value.get_type() == sol::type::number) {
        return "the number " + std::to_string(value.as<double>());
    }
    return "a " + sol::type_name(value.lua_state(), value.get_type());
}

void requireVector(const sol::object &value, const std::string &name, int width) {
    const std::string context = "setField: field '" + name + "'";
    switch (width) {
    case 2:
        requireVecShape<IRMath::vec2>(value, context.c_str(), "vec2");
        break;
    case 3:
        requireVecShape<IRMath::vec3>(value, context.c_str(), "vec3");
        break;
    default:
        requireVecShape<IRMath::vec4>(value, context.c_str(), "vec4");
        break;
    }
}

} // namespace

int LuaCppColumnView::requireRow(const char *method, const sol::object &row) const {
    const int rows = IRMath::min(m_length, *m_liveRows);
    if (row.get_type() == sol::type::number) {
        const double number = row.as<double>();
        if (number >= 0.0 && number < static_cast<double>(rows) &&
            number == IRMath::floor(number)) {
            return static_cast<int>(number);
        }
    }
    throw sol::error{
        std::string{method} + ": row must be a whole number in 0.." + std::to_string(rows - 1) +
        ", got " + describeValue(row)
    };
}

const LuaColumnField *LuaCppColumnView::requireField(
    const char *method, const sol::object &name, sol::this_state ts
) const {
    if (name.get_type() != sol::type::string) {
        throw sol::error{std::string{method} + ": the field name must be a string"};
    }
    const std::string fieldName = name.as<std::string>();
    if (auto it = m_accessor->fields_.find(fieldName); it != m_accessor->fields_.end()) {
        return &it->second;
    }
    if (!m_accessor->hasMember_(ts, fieldName)) {
        throw sol::error{std::string{method} + ": field '" + fieldName + "' does not exist"};
    }
    return nullptr;
}

std::tuple<bool, sol::object> LuaCppColumnView::readField(
    const sol::object &row, const sol::object &name, sol::this_state ts
) const {
    const int rowIndex = requireRow("getField", row);
    const LuaColumnField *field = requireField("getField", name, ts);
    if (field == nullptr) {
        return {false, sol::make_object(ts, sol::lua_nil)};
    }
    return {true, field->copy_(sol::state_view{ts}, m_data, rowIndex)};
}

bool LuaCppColumnView::writeField(
    const sol::object &row, const sol::object &name, const sol::object &value, sol::this_state ts
) const {
    if (m_readOnly) {
        throw sol::error{"setField on a column the system listed under 'reads'"};
    }
    const int rowIndex = requireRow("setField", row);
    const LuaColumnField *field = requireField("setField", name, ts);
    if (field == nullptr) {
        return false;
    }
    if (field->scalar_ == LuaColumnScalar::NONE) {
        if (!field->holds_(value)) {
            throw sol::error{
                "setField: field '" + name.as<std::string>() + "' cannot hold " +
                describeValue(value)
            };
        }
        return false;
    }

    void *cell = field->address_(m_data, rowIndex);
    const char *expected = "a boolean";
    switch (field->scalar_) {
    case LuaColumnScalar::FLOAT:
        if (value.get_type() == sol::type::number) {
            *static_cast<float *>(cell) = static_cast<float>(value.as<double>());
            return true;
        }
        expected = "a number";
        break;
    case LuaColumnScalar::INT32:
        if (value.get_type() == sol::type::number) {
            const double number = value.as<double>();
            if (number >= std::numeric_limits<std::int32_t>::min() &&
                number <= std::numeric_limits<std::int32_t>::max() &&
                number == IRMath::floor(number)) {
                *static_cast<std::int32_t *>(cell) = static_cast<std::int32_t>(number);
                return true;
            }
        }
        expected = "a whole number in the int32 range";
        break;
    case LuaColumnScalar::BOOL:
        if (value.get_type() == sol::type::boolean) {
            *static_cast<bool *>(cell) = value.as<bool>();
            return true;
        }
        break;
    case LuaColumnScalar::NONE:
        break;
    }
    throw sol::error{
        "setField: field '" + name.as<std::string>() + "' takes " + expected + ", got " +
        describeValue(value)
    };
}

sol::object LuaCppColumnView::copyRow(int row, sol::this_state ts) const {
    return m_accessor->copyReader_(sol::state_view{ts}, m_data, row);
}

void *LuaCppColumnView::firstRowSlot() const {
    return m_accessor->storage_(m_data).firstRowSlot_;
}

sol::table LuaCppColumnView::layout(sol::this_state ts) const {
    sol::state_view lua{ts};
    const LuaColumnStorage storage = m_accessor->storage_(m_data);
    sol::table fields = lua.create_table();
    if (storage.firstRowSlot_ != nullptr) {
        const auto *firstRow = static_cast<const std::byte *>(storage.firstRow_);
        for (const auto &[name, field] : m_accessor->fields_) {
            if (field.scalar_ == LuaColumnScalar::NONE) {
                continue;
            }
            const auto *cell = static_cast<const std::byte *>(field.address_(m_data, 0));
            fields[name] = lua.create_table_with(
                "scalar",
                static_cast<int>(field.scalar_),
                "offset",
                static_cast<lua_Integer>(cell - firstRow)
            );
        }
    }
    return lua
        .create_table_with("stride", static_cast<lua_Integer>(storage.stride_), "fields", fields);
}

LuaCppColumnViews::LuaCppColumnViews(sol::state_view lua) {
    sol::table column = lua.create_table();
    column.set_function("at", &LuaCppColumnView::at);
    column.set_function("setAt", &LuaCppColumnView::setAt);
    column.set_function("getElem", &LuaCppColumnView::getElem);
    column.set_function("setElem", &LuaCppColumnView::setElem);
    column.set_function("readField", &LuaCppColumnView::readField);
    column.set_function("writeField", &LuaCppColumnView::writeField);
    column.set_function("copyRow", &LuaCppColumnView::copyRow);
    column.set_function("requireVector", &requireVector);
    column.set_function("layout", &LuaCppColumnView::layout);
    column.set_function("firstRowSlot", [](const LuaCppColumnView &view) {
        return sol::lightuserdata_value{view.firstRowSlot()};
    });

    static_assert(std::is_same_v<int, std::int32_t>, "the live row count is read as an int32_t");
    static_assert(sizeof(bool) == 1, "a bool field is read as an FFI bool");
    const sol::protected_function source = lua.load(kColumnViewSource, "=IRLuaCppColumnView");
    std::tie(m_open, m_close, getField_, setField_) = requireValid<std::tuple<
        sol::protected_function,
        sol::protected_function,
        sol::protected_function,
        sol::protected_function>>(
        source(
            openPrivateFfi(lua),
            column,
            static_cast<int>(LuaColumnScalar::FLOAT),
            static_cast<int>(LuaColumnScalar::INT32),
            static_cast<int>(LuaColumnScalar::BOOL),
            std::numeric_limits<std::int32_t>::min(),
            std::numeric_limits<std::int32_t>::max()
        )
    );
}

sol::table
LuaCppColumnViews::open(const LuaCppColumnView &column, IREntity::ComponentId componentId) const {
    return requireValid<sol::table>(m_open(
        column,
        static_cast<lua_Integer>(componentId),
        column.length(),
        sol::lightuserdata_value{const_cast<int *>(column.liveRows())},
        !column.readOnly()
    ));
}

void LuaCppColumnViews::close(const sol::table &view) const {
    m_close(view);
}

} // namespace IRScript

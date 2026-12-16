#ifndef IRREDEN_LAYOUT_H
#define IRREDEN_LAYOUT_H

#include <irreden/asset/json_reader.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_layout_leaf.hpp>
#include <irreden/render/components/component_layout_state.hpp>
#include <irreden/render/components/component_splitter.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/gui_canvas.hpp>
#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/render/layout_types.hpp>

#include <string>
#include <vector>
#include <string_view>
#include <cstdint>
#include <limits>

namespace IRPrefab::Layout {

// -----------------------------------------------------------------------
// Singleton state accessor
// -----------------------------------------------------------------------

inline IRComponents::C_LayoutState &getLayout() {
    return IREntity::singleton<IRComponents::C_LayoutState>();
}

// -----------------------------------------------------------------------
// Tree-building API (called once at init)
// -----------------------------------------------------------------------

// Returns new node index.
inline int addNode(LayoutNode node, int parentIdx) {
    auto &ls = getLayout();
    int idx = static_cast<int>(ls.nodes_.size());
    node.parent_ = parentIdx;
    ls.authoredSizes_.push_back(node.spec_);
    ls.nodes_.push_back(std::move(node));
    if (parentIdx >= 0) {
        ls.nodes_[parentIdx].children_.push_back(idx);
    }
    return idx;
}

inline bool isContainerNode(const LayoutNode &node) {
    return node.type_ == LayoutNode::Type::ROW || node.type_ == LayoutNode::Type::COLUMN;
}

namespace detail {

// Pins an adjacent child pair to pixel sizes so the split is stable across frames.
inline void pinFixedPx(LayoutNode &childA, LayoutNode &childB, int pxA, int pxB) {
    childA.spec_.mode_ = SizeMode::FIXED_PX;
    childA.spec_.value_ = static_cast<float>(pxA);
    childB.spec_.mode_ = SizeMode::FIXED_PX;
    childB.spec_.value_ = static_cast<float>(pxB);
}

// True when @p value's source token in @p json is a bare digit run: no sign,
// fraction or exponent. `JsonValue` keeps only the parsed double, so `30.0`
// and `3e1` would otherwise read as the integer 30.
inline bool isDigitToken(std::string_view json, const IRAsset::JsonValue &value) {
    std::size_t lineStart = json.starts_with("\xEF\xBB\xBF") ? 3 : 0;
    for (std::uint32_t line = 1; line < value.line(); ++line) {
        lineStart = json.find('\n', lineStart);
        if (lineStart == std::string_view::npos) {
            return false;
        }
        ++lineStart;
    }
    const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    const std::size_t begin = lineStart + value.column() - 1;
    std::size_t end = begin;
    while (end < json.size() && isDigit(json[end])) {
        ++end;
    }
    return end > begin &&
           (end == json.size() || (json[end] != '.' && json[end] != 'e' && json[end] != 'E'));
}

} // namespace detail

inline int makeRow(int parentIdx, SizeSpec spec, std::string id = "") {
    LayoutNode n;
    n.type_ = LayoutNode::Type::ROW;
    n.spec_ = spec;
    n.id_ = std::move(id);
    return addNode(std::move(n), parentIdx);
}

inline int makeColumn(int parentIdx, SizeSpec spec, std::string id = "") {
    LayoutNode n;
    n.type_ = LayoutNode::Type::COLUMN;
    n.spec_ = spec;
    n.id_ = std::move(id);
    return addNode(std::move(n), parentIdx);
}

inline int makeLeaf(int parentIdx, SizeSpec spec, IREntity::EntityId widget, std::string id = "") {
    LayoutNode n;
    n.type_ = LayoutNode::Type::LEAF;
    n.spec_ = spec;
    n.id_ = std::move(id);
    n.widgetEntity_ = widget;
    // Stamp the C_LayoutLeaf component onto the widget entity
    const int idx = addNode(std::move(n), parentIdx);
    IREntity::setComponent(widget, IRComponents::C_LayoutLeaf{idx});
    return idx;
}

// Call after all nodes are added. Creates splitter entities between every
// pair of adjacent children in ROW/COLUMN nodes.
inline void buildSplitters();

// Set root bounds and root node index. Call before any compute().
inline void setRoot(int nodeIdx, IRMath::ivec2 pos, IRMath::ivec2 size, bool fitSplits = false) {
    auto &ls = getLayout();
    ls.root_ = nodeIdx;
    ls.rootPos_ = pos;
    ls.rootSize_ = size;
    ls.fitSplits_ = fitSplits;
    ls.followCanvas_ = false;
}

// For a full-canvas dockspace. Each fixed/fraction pair retains its fixed
// pane's chosen size while the fractional pane absorbs window changes.
inline void setCanvasRoot(int nodeIdx) {
    setRoot(nodeIdx, {0, 0}, IRPrefab::GuiCanvas::size(), true);
    getLayout().followCanvas_ = true;
}

inline std::uint64_t revision() {
    return getLayout().revision_;
}

inline IRMath::ivec4 leafRect(IREntity::EntityId widget) {
    const auto &leaf = IREntity::getComponent<IRComponents::C_LayoutLeaf>(widget);
    const auto &node = getLayout().nodes_[leaf.nodeIdx_];
    return IRMath::ivec4(node.pos_.x, node.pos_.y, node.size_.x, node.size_.y);
}

// -----------------------------------------------------------------------
// Layout computation (called each frame by LAYOUT_COMPUTE beginTick)
// -----------------------------------------------------------------------

inline void computeNode(int nodeIdx, IRMath::ivec2 pos, IRMath::ivec2 size);

inline void compute() {
    auto &ls = getLayout();
    if (ls.root_ < 0)
        return;
    if (ls.followCanvas_) {
        ls.rootSize_ = IRPrefab::GuiCanvas::size();
    }
    ls.rectanglesChanged_ = false;
    computeNode(ls.root_, ls.rootPos_, ls.rootSize_);
    if (ls.rectanglesChanged_) {
        ++ls.revision_;
    }
}

inline const LayoutNode &getNode(int idx) {
    return getLayout().nodes_[idx];
}

inline void computeNode(int nodeIdx, IRMath::ivec2 pos, IRMath::ivec2 size) {
    auto &ls = getLayout();
    auto &node = ls.nodes_[nodeIdx];
    ls.rectanglesChanged_ = ls.rectanglesChanged_ || node.pos_ != pos || node.size_ != size;
    node.pos_ = pos;
    node.size_ = size;

    if (node.type_ == LayoutNode::Type::LEAF) {
        // Positions are pulled by LAYOUT_COMPUTE tick; nothing to recurse.
        return;
    }

    const bool isRow = (node.type_ == LayoutNode::Type::ROW);
    const int axis = isRow ? 0 : 1;
    const int cross = isRow ? 1 : 0;

    const int numChildren = static_cast<int>(node.children_.size());
    if (numChildren == 0)
        return;

    const int numSplitters = numChildren - 1;
    const int splitterTotalPx = numSplitters * kSplitterThickness;
    const int availableMain = size[axis] - splitterTotalPx;

    // A drag or saved layout pins both siblings. Restore the authored
    // flexible side and cap its neighbor without losing its preferred size.
    if (ls.fitSplits_ && numChildren == 2) {
        const int a = node.children_[0], b = node.children_[1];
        if (ls.authoredSizes_[a].mode_ != ls.authoredSizes_[b].mode_) {
            const int fixed = ls.authoredSizes_[a].mode_ == SizeMode::FIXED_PX ? a : b;
            const int flex = fixed == a ? b : a;
            ls.nodes_[flex].spec_ = ls.authoredSizes_[flex];
            auto &spec = ls.nodes_[fixed].spec_;
            spec.maxPx_ = IRMath::clamp(
                availableMain - ls.nodes_[flex].spec_.minPx_,
                spec.minPx_,
                ls.authoredSizes_[fixed].maxPx_
            );
        }
    }

    // Compute fixed total and fraction weight total
    int fixedTotal = 0;
    float fractionTotal = 0.0f;
    for (int ci : node.children_) {
        auto &child = ls.nodes_[ci];
        if (child.spec_.mode_ == SizeMode::FIXED_PX) {
            fixedTotal += IRMath::clamp(
                static_cast<int>(child.spec_.value_),
                child.spec_.minPx_,
                child.spec_.maxPx_
            );
        } else {
            fractionTotal += child.spec_.value_;
        }
    }
    const int fractionPool = availableMain - fixedTotal;

    // Assign positions and recurse
    int cursor = pos[axis];
    for (int i = 0; i < numChildren; ++i) {
        const int ci = node.children_[i];
        auto &child = ls.nodes_[ci];

        int childMain;
        if (child.spec_.mode_ == SizeMode::FIXED_PX) {
            childMain = IRMath::clamp(
                static_cast<int>(child.spec_.value_),
                child.spec_.minPx_,
                child.spec_.maxPx_
            );
        } else {
            const float frac = (fractionTotal > 0.0f) ? (child.spec_.value_ / fractionTotal) : 1.0f;
            childMain = IRMath::clamp(
                static_cast<int>(frac * static_cast<float>(fractionPool)),
                child.spec_.minPx_,
                child.spec_.maxPx_
            );
        }

        IRMath::ivec2 childPos;
        childPos[axis] = cursor;
        childPos[cross] = pos[cross];
        IRMath::ivec2 childSize;
        childSize[axis] = childMain;
        childSize[cross] = size[cross];

        computeNode(ci, childPos, childSize);
        cursor += childMain;

        // Position splitter entity between this child and the next
        if (i < numSplitters && i < static_cast<int>(node.splitterEntities_.size())) {
            const IREntity::EntityId se = node.splitterEntities_[i];
            if (se != IREntity::kNullEntity) {
                auto &sp = IREntity::getComponent<IRComponents::C_GuiPosition>(se);
                sp.pos_[axis] = cursor;
                sp.pos_[cross] = pos[cross];

                IRMath::ivec2 splitterSize;
                splitterSize[axis] = kSplitterThickness;
                splitterSize[cross] = size[cross];

                auto &sw = IREntity::getComponent<IRComponents::C_Widget>(se);
                sw.size_ = splitterSize;
                auto &sh = IREntity::getComponent<IRComponents::C_HitBox2DGui>(se);
                sh.size_ = splitterSize;
            }
            cursor += kSplitterThickness;
        }
    }
}

// -----------------------------------------------------------------------
// Splitter entity creation
// -----------------------------------------------------------------------

inline void buildSplitters() {
    auto &ls = getLayout();
    for (int pi = 0; pi < static_cast<int>(ls.nodes_.size()); ++pi) {
        auto &node = ls.nodes_[pi];
        if (node.type_ == LayoutNode::Type::LEAF)
            continue;
        const int numChildren = static_cast<int>(node.children_.size());
        const bool isRow = (node.type_ == LayoutNode::Type::ROW);

        node.splitterEntities_.resize(numChildren > 0 ? numChildren - 1 : 0, IREntity::kNullEntity);

        for (int i = 0; i < numChildren - 1; ++i) {
            IRComponents::C_Splitter splitterData;
            splitterData.parentNodeIdx_ = pi;
            splitterData.childIdx_ = i;
            splitterData.isRow_ = isRow;

            // Start with a placeholder size; compute() will set the real bounds
            IRMath::ivec2 dummySize(kSplitterThickness, kSplitterThickness);
            IREntity::EntityId se = IREntity::createEntity(
                IRComponents::C_Widget{IRComponents::WidgetKind::PANEL, dummySize},
                IRComponents::C_GuiPosition{IRMath::ivec2(0, 0)},
                IRComponents::C_GuiElement{},
                IRComponents::C_WidgetState{},
                splitterData,
                IRComponents::C_HitBox2DGui{dummySize}
            );
            node.splitterEntities_[i] = se;
        }
    }
    ls.topologySealed_ = true;
}

// -----------------------------------------------------------------------
// Splitter drag
// -----------------------------------------------------------------------

inline bool isDraggingSplitter() {
    return getLayout().dragSplitterParent_ >= 0;
}

inline void beginSplitterDrag(int parentNodeIdx, int childIdx, IRMath::ivec2 mousePosGui) {
    auto &ls = getLayout();
    auto &node = ls.nodes_[parentNodeIdx];
    if (childIdx < 0 || childIdx + 1 >= static_cast<int>(node.children_.size()))
        return;

    ls.dragSplitterParent_ = parentNodeIdx;
    ls.dragSplitterChildIdx_ = childIdx;
    ls.dragStartMouse_ = mousePosGui;

    const bool isRow = (node.type_ == LayoutNode::Type::ROW);
    const int axis = isRow ? 0 : 1;
    ls.dragStartSizeA_ = ls.nodes_[node.children_[childIdx]].size_[axis];
    ls.dragStartSizeB_ = ls.nodes_[node.children_[childIdx + 1]].size_[axis];
}

inline void updateSplitterDrag(IRMath::ivec2 mousePosGui) {
    if (!isDraggingSplitter())
        return;

    auto &ls = getLayout();
    auto &parentNode = ls.nodes_[ls.dragSplitterParent_];
    const bool isRow = (parentNode.type_ == LayoutNode::Type::ROW);
    const int axis = isRow ? 0 : 1;

    const int delta = mousePosGui[axis] - ls.dragStartMouse_[axis];

    auto &childA = ls.nodes_[parentNode.children_[ls.dragSplitterChildIdx_]];
    auto &childB = ls.nodes_[parentNode.children_[ls.dragSplitterChildIdx_ + 1]];

    const int totalPx = ls.dragStartSizeA_ + ls.dragStartSizeB_;
    const int newA = IRMath::clamp(
        ls.dragStartSizeA_ + delta,
        childA.spec_.minPx_,
        totalPx - childB.spec_.minPx_
    );
    const int newB = IRMath::clamp(totalPx - newA, childB.spec_.minPx_, childB.spec_.maxPx_);

    detail::pinFixedPx(childA, childB, newA, newB);
}

inline void endSplitterDrag() {
    auto &ls = getLayout();
    ls.dragSplitterParent_ = -1;
    ls.dragSplitterChildIdx_ = -1;
}

// -----------------------------------------------------------------------
// Panel drag-to-dock
// -----------------------------------------------------------------------

inline bool isDraggingPanel() {
    return getLayout().draggedPanelEntity_ != IREntity::kNullEntity;
}

inline int getDraggedPanelNodeIdx() {
    return getLayout().draggedPanelNodeIdx_;
}
inline IRMath::ivec2 getDragCurrentPos() {
    return getLayout().dragCurrentPos_;
}

inline void beginPanelDrag(
    int nodeIdx, IREntity::EntityId entity, IRMath::ivec2 mousePos, IRMath::ivec2 panelPos
) {
    auto &ls = getLayout();
    ls.draggedPanelNodeIdx_ = nodeIdx;
    ls.draggedPanelEntity_ = entity;
    ls.dragOffset_ = mousePos - panelPos;
    ls.dragCurrentPos_ = panelPos;
}

inline void updatePanelDrag(IRMath::ivec2 mousePos) {
    auto &ls = getLayout();
    ls.dragCurrentPos_ = mousePos - ls.dragOffset_;
}

// Returns the node index of the leaf whose center the mouse is nearest
// to, excluding the dragged panel's own node. Returns -1 if the mouse
// is not over any leaf zone.
inline int checkDropTarget(IRMath::ivec2 mousePos) {
    auto &ls = getLayout();
    int best = -1;
    int bestDist2 = kDockTargetSize * kDockTargetSize;
    for (int i = 0; i < static_cast<int>(ls.nodes_.size()); ++i) {
        if (i == ls.draggedPanelNodeIdx_)
            continue;
        const auto &n = ls.nodes_[i];
        if (n.type_ != LayoutNode::Type::LEAF)
            continue;
        const IRMath::ivec2 center = n.pos_ + n.size_ / 2;
        const int dx = mousePos.x - center.x;
        const int dy = mousePos.y - center.y;
        const int d2 = dx * dx + dy * dy;
        if (d2 < bestDist2) {
            bestDist2 = d2;
            best = i;
        }
    }
    return best;
}

// Swap the widget entities of two LEAF nodes, updating their C_LayoutLeaf
// components.
// Private to endPanelDrag; call endPanelDrag instead to ensure drag state is cleared.
inline void endPanelDragImpl(int fromNodeIdx, int toNodeIdx) {
    if (fromNodeIdx < 0 || toNodeIdx < 0)
        return;
    auto &ls = getLayout();
    auto &from = ls.nodes_[fromNodeIdx];
    auto &to = ls.nodes_[toNodeIdx];
    if (from.type_ != LayoutNode::Type::LEAF || to.type_ != LayoutNode::Type::LEAF)
        return;

    std::swap(from.widgetEntity_, to.widgetEntity_);

    // Re-stamp C_LayoutLeaf on both entities so the compute tick binds correctly
    if (from.widgetEntity_ != IREntity::kNullEntity)
        IREntity::setComponent(from.widgetEntity_, IRComponents::C_LayoutLeaf{fromNodeIdx});
    if (to.widgetEntity_ != IREntity::kNullEntity)
        IREntity::setComponent(to.widgetEntity_, IRComponents::C_LayoutLeaf{toNodeIdx});
    ++ls.revision_;
}

inline void cancelPanelDrag() {
    auto &ls = getLayout();
    ls.draggedPanelEntity_ = IREntity::kNullEntity;
    ls.draggedPanelNodeIdx_ = -1;
}

inline void endPanelDrag(IRMath::ivec2 mousePos) {
    const int dropTarget = checkDropTarget(mousePos);
    if (dropTarget >= 0) {
        endPanelDragImpl(getLayout().draggedPanelNodeIdx_, dropTarget);
    }
    cancelPanelDrag();
}

// -----------------------------------------------------------------------
// Input helpers (shared by widget input systems)
// -----------------------------------------------------------------------

// The "gui" canvas size in trixels, or zero with no render manager or no such
// canvas (headless).
inline IRMath::ivec2 guiCanvasSize() {
    return IRPrefab::GuiCanvas::size();
}

// Returns current mouse position in GUI trixel space. Call once per frame
// in beginTick() and cache on System<N>.
inline IRMath::vec2 mousePositionInGuiTrixels() {
    const auto *canvasTextures = IRPrefab::GuiCanvas::texturesOrNull();
    if (canvasTextures == nullptr) {
        return IRMath::vec2(0.0f);
    }
    const auto &framebuffer =
        IREntity::getComponent<IRComponents::C_TrixelCanvasFramebuffer>("mainFramebuffer");
    const IRMath::vec2 fbRes = IRMath::vec2(framebuffer.getResolutionPlusBuffer());
    const IRMath::vec2 guiSize = IRMath::vec2(canvasTextures->size_);
    return IRRender::getMousePositionMainFramebuffer() / fbRes * guiSize;
}

// -----------------------------------------------------------------------
// Serialization — stores each leaf's stable `id_` → current pixel size.
// Format:
// {"v":1,"leafSizes":[{"id":"left","w":240,"h":600},...],"splitters":[{"p":0,"i":0,"a":240,"b":600},...]}
// -----------------------------------------------------------------------

inline std::string serialize() {
    const auto &ls = getLayout();
    std::string out;
    out.reserve(256);
    out += "{\"v\":1,\"leafSizes\":[";
    bool firstLeaf = true;
    for (const auto &n : ls.nodes_) {
        if (n.type_ != LayoutNode::Type::LEAF || n.id_.empty())
            continue;
        if (!firstLeaf)
            out += ',';
        firstLeaf = false;
        out += "{\"id\":\"";
        out += n.id_;
        out += "\",\"w\":";
        out += std::to_string(n.size_.x);
        out += ",\"h\":";
        out += std::to_string(n.size_.y);
        out += '}';
    }
    out += "],\"splitters\":[";
    bool firstSpl = true;
    for (int pi = 0; pi < static_cast<int>(ls.nodes_.size()); ++pi) {
        const auto &pn = ls.nodes_[pi];
        if (pn.type_ == LayoutNode::Type::LEAF)
            continue;
        const bool isRow = (pn.type_ == LayoutNode::Type::ROW);
        const int axis = isRow ? 0 : 1;
        for (int i = 0; i + 1 < static_cast<int>(pn.children_.size()); ++i) {
            const auto &a = ls.nodes_[pn.children_[i]];
            const auto &b = ls.nodes_[pn.children_[i + 1]];
            if (!firstSpl)
                out += ',';
            firstSpl = false;
            out += "{\"p\":";
            out += std::to_string(pi);
            out += ",\"i\":";
            out += std::to_string(i);
            out += ",\"a\":";
            out += std::to_string(a.size_[axis]);
            out += ",\"b\":";
            out += std::to_string(b.size_[axis]);
            out += '}';
        }
    }
    out += "]}";
    return out;
}

// Restores splitter sizes from the format above; leaf sizes are recomputed by
// the layout pass, so `leafSizes` is accepted but not read. Strict: version 1,
// one record per splitter in (parent, child) order, positive sizes, exactly the
// keys p/i/a/b per record, and `v` plus every record field a bare digit token
// (no sign, fraction or exponent). Member order inside an object is not
// significant. Nothing is mutated unless the whole string is valid.
inline bool deserialize(std::string_view json) {
    const auto root = IRAsset::parseJson(json);
    if (!root || !root->isObject()) {
        return false;
    }
    const auto version = root->find("v");
    if (version == nullptr || version->asInt() != 1 || !detail::isDigitToken(json, *version)) {
        return false;
    }
    const auto splitters = root->find("splitters");
    const IRAsset::JsonArray *records = splitters != nullptr ? splitters->asArray() : nullptr;
    if (records == nullptr) {
        return false;
    }

    auto &ls = getLayout();
    std::size_t expectedCount = 0;
    for (const auto &node : ls.nodes_) {
        if (isContainerNode(node) && !node.children_.empty()) {
            expectedCount += node.children_.size() - 1;
        }
    }
    if (records->size() != expectedCount) {
        return false;
    }

    struct Allocation {
        int parent_;
        int child_;
        int sizeA_;
        int sizeB_;
    };
    std::vector<Allocation> parsed;
    parsed.reserve(expectedCount);
    const auto readInt =
        [json](const IRAsset::JsonValue &record, std::string_view key, int minimum, int &out) {
            const auto *field = record.find(key);
            const auto value = field != nullptr ? field->asInt() : std::nullopt;
            if (!value || *value < minimum || *value > std::numeric_limits<int>::max() ||
                !detail::isDigitToken(json, *field)) {
                return false;
            }
            out = static_cast<int>(*value);
            return true;
        };
    for (const auto &record : *records) {
        const auto *members = record.asObject();
        Allocation value{};
        if (members == nullptr || members->size() != 4 || !readInt(record, "p", 0, value.parent_) ||
            !readInt(record, "i", 0, value.child_) || !readInt(record, "a", 1, value.sizeA_) ||
            !readInt(record, "b", 1, value.sizeB_)) {
            return false;
        }
        parsed.push_back(value);
    }

    std::size_t record = 0;
    for (int parent = 0; parent < static_cast<int>(ls.nodes_.size()); ++parent) {
        const auto &node = ls.nodes_[parent];
        if (!isContainerNode(node)) {
            continue;
        }
        for (int child = 0; child + 1 < static_cast<int>(node.children_.size()); ++child) {
            const auto &allocation = parsed[record++];
            if (allocation.parent_ != parent || allocation.child_ != child) {
                return false;
            }
        }
    }

    for (const auto &allocation : parsed) {
        auto &parent = ls.nodes_[allocation.parent_];
        detail::pinFixedPx(
            ls.nodes_[parent.children_[allocation.child_]],
            ls.nodes_[parent.children_[allocation.child_ + 1]],
            allocation.sizeA_,
            allocation.sizeB_
        );
    }
    return true;
}

} // namespace IRPrefab::Layout

#endif /* IRREDEN_LAYOUT_H */

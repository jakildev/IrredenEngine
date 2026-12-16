#ifndef I_COMPONENT_DATA_H
#define I_COMPONENT_DATA_H

#include <irreden/ir_profile.hpp>

#include <irreden/entity/ir_entity_types.hpp>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace IREntity {

// TODO: This is a good example of why some standardization for components
// could be good, instead of just having them any struct. Enforcing on this
// level is fine too
template <typename Component> struct HasOnDestroy {
  private:
    template <typename U>
    static constexpr auto test(int) -> decltype(std::declval<U>().onDestroy(), std::true_type());

    template <typename> static constexpr std::false_type test(...);

  public:
    static constexpr bool value = decltype(test<Component>(0))::value;
};

// IR: 119

class IComponentData {
  public:
    virtual ~IComponentData() = default;
    virtual int size() const = 0;
    virtual smart_ComponentData cloneEmpty() const = 0;
    virtual void moveDataAndPack(IComponentData *dest, const int indexSource) = 0;
    // Appends every row to @p dest in row order and leaves this column empty.
    virtual void moveAllInto(IComponentData *dest) = 0;
    virtual void pushCopyData(IComponentData *dest, const int indexSource) = 0;
    virtual void removeDataAndPack(const int index) = 0;
    virtual void destroy(const int index) = 0;

    // Append a default-constructed row. Default impl returns false because
    // C++-typed components may have a deleted default ctor (e.g.
    // C_CanvasAOTexture); callers MUST add those via the template
    // setComponent<T> path with an explicit value. Lua-typed components
    // (IComponentDataLuaTyped) override this to push the schema's defaults.
    virtual bool appendDefaultRow() {
        return false;
    }

    // Make room for @p rows rows without changing the size. Storage that
    // cannot reserve keeps the default no-op.
    virtual void reserveRows(int /*rows*/) {}
};

template <typename Component> class IComponentDataImpl : public IComponentData {
  public:
    /* TODO: Maybe make this private and use a getter */
    std::vector<Component> dataVector;
    IComponentDataImpl() {}
    virtual ~IComponentDataImpl() {}
    inline virtual int size() const override {
        return dataVector.size();
    }

    virtual smart_ComponentData cloneEmpty() const override {
        return std::make_unique<IComponentDataImpl<Component>>();
    }

    virtual void reserveRows(int rows) override {
        dataVector.reserve(static_cast<std::size_t>(rows));
    }

    // Archetype moves and the swap-and-pop both move rows, never copy them: a
    // component's heap storage keeps its address across structural changes, so
    // views into it held by other components (spans into a container member)
    // stay valid. A copy would free the storage those views alias.
    virtual void moveDataAndPack(IComponentData *dest, const int indexSource) override {
        IComponentDataImpl<Component> *castedDest =
            static_cast<IComponentDataImpl<Component> *>(dest);
        castedDest->dataVector.push_back(std::move(this->dataVector[indexSource]));
        packInto(indexSource);
    }

    virtual void moveAllInto(IComponentData *dest) override {
        std::vector<Component> &destData =
            static_cast<IComponentDataImpl<Component> *>(dest)->dataVector;
        if (destData.empty()) {
            destData.swap(this->dataVector);
        } else {
            destData.reserve(destData.size() + this->dataVector.size());
            for (Component &row : this->dataVector) {
                destData.push_back(std::move(row));
            }
        }
        this->dataVector.clear();
    }

    virtual void pushCopyData(IComponentData *dest, const int indexSource) override {
        IComponentDataImpl<Component> *castedDest =
            static_cast<IComponentDataImpl<Component> *>(dest);
        castedDest->dataVector.push_back(this->dataVector[indexSource]);
    }

    virtual void removeDataAndPack(const int index) override {
        IR_ASSERT(index < size(), "Attempted to remove data with index out of bounds");
        packInto(index);
    }

    virtual void destroy(const int index) override {
        // Check if Component has an onDestroy method, if it does call it
        if constexpr (HasOnDestroy<Component>::value) {
            this->dataVector[index].onDestroy();
        }
    }

  private:
    // Fill row @p index from the back row and drop the back. The back row skips
    // the move: self-move-assignment is not safe for every component type.
    void packInto(const int index) {
        if (static_cast<std::size_t>(index) + 1 != this->dataVector.size()) {
            this->dataVector[index] = std::move(this->dataVector.back());
        }
        this->dataVector.pop_back();
    }
};

template <typename Component>
IComponentDataImpl<Component> *castComponentDataPointer(IComponentData *data) {
    return static_cast<IComponentDataImpl<Component> *>(data);
}

} // namespace IREntity

#endif /* I_COMPONENT_DATA_H */

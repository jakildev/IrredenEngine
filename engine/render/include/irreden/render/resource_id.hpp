#ifndef RESOURCE_ID_H
#define RESOURCE_ID_H

#include <cstdint>

namespace IRRender {

/// Opaque handle returned by @c createResource<T>() / @c createNamedResource<T>().
/// Pass to @c getResource<T>() / @c destroyResource<T>().
typedef uint32_t ResourceId;

/// Internal type discriminant used by @c RenderingResourceManager; not used by callers.
typedef uint32_t ResourceType;

} // namespace IRRender

#endif /* RESOURCE_ID_H */

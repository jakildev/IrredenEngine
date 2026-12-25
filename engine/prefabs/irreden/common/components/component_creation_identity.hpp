#ifndef COMPONENT_CREATION_IDENTITY_H
#define COMPONENT_CREATION_IDENTITY_H

#include <irreden/asset/creation_manifest.hpp>

#include <string>
#include <vector>

namespace IRComponents {

struct C_CreationIdentity {
    std::string title_;
    std::string description_;
    IRAsset::CreationTier tier_ = IRAsset::CreationTier::UNSPECIFIED;
    std::vector<IRAsset::CreationSource> sources_;
    bool loaded_ = false;
};

} // namespace IRComponents

#endif /* COMPONENT_CREATION_IDENTITY_H */

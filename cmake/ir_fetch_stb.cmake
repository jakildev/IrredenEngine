# The one declaration of the stb dependency. Every target that compiles against
# the stb headers includes this file, so they cannot disagree on the revision
# (FetchContent keeps the first declaration of a name and ignores the rest).
#
# Sets stbimage_SOURCE_DIR in the including directory's scope.
#
include(FetchContent)
include("${CMAKE_CURRENT_LIST_DIR}/ir_dependency_pins.cmake")

FetchContent_Declare(
    stbimage
    GIT_REPOSITORY ${IR_PIN_STB_REPOSITORY}
    GIT_TAG ${IR_PIN_STB_TAG}
)
FetchContent_MakeAvailable(stbimage)

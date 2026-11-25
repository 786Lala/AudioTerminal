// The miniaudio implementation lives in its own translation unit so editing
// the player does not recompile a 4 MB header every build.
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MINIAUDIO_IMPLEMENTATION
#include "../vendor/miniaudio.h"

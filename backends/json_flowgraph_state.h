#pragma once
#include <horus.h>

namespace hui
{
/// Serialize a flowgraph state to a JSON string.
/// Nodes (including their collapsed flags), links, pan, zoom, snap to grid, the signal one-to-one option, link style, connection rules and slot type colors are written.
/// Node templates, preview callbacks, user data, selection and the flow animation are not serialized.
/// \param state the flowgraph state to serialize
HUI_API std::string flowGraphStateToJson(const FlowGraphState& state);
/// Parse a flowgraph state from a JSON string.
/// Replaces the graph nodes, links, view and settings fields present in the JSON, keeps node templates.
/// \param state the state to fill
/// \param json the JSON text
/// \return true if the JSON was valid
HUI_API bool flowGraphStateFromJson(FlowGraphState& state, const char* json);
/// Save a flowgraph state to a JSON file, uses the Horus file I/O services.
/// \param state the flowgraph state to save
/// \param filename the JSON filename, relative to executable
/// \return true if the file was written
HUI_API bool flowGraphStateSaveToFile(const FlowGraphState& state, const char* filename);
/// Load a flowgraph state from a JSON file, uses the Horus file I/O services.
/// \param state the state to fill
/// \param filename the JSON filename, relative to executable
/// \return true if the file was read and parsed
HUI_API bool flowGraphStateLoadFromFile(FlowGraphState& state, const char* filename);
}

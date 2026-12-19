#include <string.h>
#include "context.h"
#include "font.h"
#include "renderer.h"
#include "theme.h"
#include "util.h"

namespace hui
{
Context* ctx = nullptr;

Context::~Context()
{
	// docking teardown is handled by ~DockingState; release any remaining
	// themes that were not explicitly destroyed by the user
	for (auto& theme : themes)
		delete theme;

	themes.clear();
	theme = nullptr;

	for (auto& dialog : customFileDialogs)
		delete dialog.second;

	customFileDialogs.clear();

	markdownDestroyStates();
}

void Context::setLabelAndId(const char* text)
{
	const char* textPtr = text ? text : "";
	auto idStart = strstr(textPtr, "##");

	id = 0;

	// we have ###, forced id specified (this is safe, since it can be /0)
	if (idStart && *(idStart + 2) == '#')
	{
		id = genId(idStart);
	}
	else if (idStart) // we have ##, hash the whole text
	{
		id = genId(textPtr);
	}
	else if(text)
	{
		id = genId(text);
	}

	widgetLabel.assign(textPtr, idStart ? idStart : textPtr + strlen(textPtr));

	if (id == 0)
	{
		id = genIdFromPosition("fromPos");
	}
}

void Context::setSkipRenderAndInput(bool skip)
{
	skipRenderAndInput = skip;
	renderer.skipRender = skip;
}


}

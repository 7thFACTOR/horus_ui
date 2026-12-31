#include "native_file_dialogs.h"
#include <nfd.h>
#include <stdlib.h>
#include <string.h>

namespace hui
{
// nfd allocates with malloc, so it must be released with free
OpenMultipleFileSet::~OpenMultipleFileSet()
{
	free(filenameBuffer);
	free(bufferIndices);
}

OpenMultipleFileSet::OpenMultipleFileSet(OpenMultipleFileSet&& other) noexcept
{
	filenameBuffer = other.filenameBuffer;
	bufferIndices = other.bufferIndices;
	count = other.count;
	other.filenameBuffer = nullptr;
	other.bufferIndices = nullptr;
	other.count = 0;
}

OpenMultipleFileSet& OpenMultipleFileSet::operator=(OpenMultipleFileSet&& other) noexcept
{
	if (this != &other)
	{
		free(filenameBuffer);
		free(bufferIndices);
		filenameBuffer = other.filenameBuffer;
		bufferIndices = other.bufferIndices;
		count = other.count;
		other.filenameBuffer = nullptr;
		other.bufferIndices = nullptr;
		other.count = 0;
	}

	return *this;
}

// copies an nfd path, always null terminating the destination
static bool copyPath(char* outPath, u32 maxOutPathSize, const char* path)
{
	if (!outPath || !maxOutPathSize)
		return false;

	outPath[0] = 0;

	if (!path)
		return false;

	size_t len = strlen(path);

	if (len >= maxOutPathSize)
	{
		len = maxOutPathSize - 1;

		// do not leave a partial utf-8 code point at the end of the truncated path
		while (len > 0 && (((u8)path[len]) & 0xC0) == 0x80)
			--len;
	}

	memcpy(outPath, path, len);
	outPath[len] = 0;
	return true;
}

bool openFileDialog(const char* filterList, const char* defaultPath, char* outPath, u32 maxOutPathSize)
{
	char* path = 0;
	auto res = NFD_OpenDialog(filterList, defaultPath, &path);

	// we clear the events, some get pushed when dialog is open
	inputEventClearQueue();

	bool ok = res == NFD_OKAY && copyPath(outPath, maxOutPathSize, path);
	free(path);
	return ok;
}

bool openMultipleFileDialog(const char* filterList, const char* defaultPath, OpenMultipleFileSet& outPathSet)
{
	nfdpathset_t outPaths;
	auto res = NFD_OpenDialogMultiple(filterList, defaultPath, &outPaths);

	inputEventClearQueue();

	if (res != NFD_OKAY)
		return false;

	// release paths from a previous call, they would be leaked otherwise
	free(outPathSet.filenameBuffer);
	free(outPathSet.bufferIndices);

	outPathSet.filenameBuffer = outPaths.buf;
	outPathSet.count = outPaths.count;
	outPathSet.bufferIndices = outPaths.indices;

	return true;
}

bool saveFileDialog(const char* filterList, const char* defaultPath, char* outPath, u32 maxOutPathSize)
{
	char* path = 0;
	auto res = NFD_SaveDialog(filterList, defaultPath, &path);

	inputEventClearQueue();

	bool ok = res == NFD_OKAY && copyPath(outPath, maxOutPathSize, path);
	free(path);
	return ok;
}

bool pickFolderDialog(const char* defaultPath, char* outPath, u32 maxOutPathSize)
{
	char* path = 0;
	auto res = NFD_PickFolder(defaultPath, &path);

	inputEventClearQueue();

	bool ok = res == NFD_OKAY && copyPath(outPath, maxOutPathSize, path);
	free(path);
	return ok;
}

}
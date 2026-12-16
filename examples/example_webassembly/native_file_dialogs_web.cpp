#include "native_file_dialogs.h"
#include <stdlib.h>

namespace hui
{
OpenMultipleFileSet::~OpenMultipleFileSet()
{
	free(filenameBuffer);
	free(bufferIndices);
}

bool openFileDialog(const char* filterList, const char* defaultPath, char* outPath, u32 maxOutPathSize)
{
	return false;
}

bool openMultipleFileDialog(const char* filterList, const char* defaultPath, OpenMultipleFileSet& outPathSet)
{
	return false;
}

bool saveFileDialog(const char* filterList, const char* defaultPath, char* outPath, u32 maxOutPathSize)
{
	return false;
}

bool pickFolderDialog(const char* defaultPath, char* outPath, u32 maxOutPathSize)
{
	return false;
}

}

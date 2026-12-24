#include "stdio_fileio.h"

namespace hui
{
static HFile open(const char* path, const char* mode)
{
	return fopen(path, mode);
}

static size_t read(HFile file, void* outData, size_t bytesToRead)
{
	if (!file || !outData || bytesToRead == 0)
		return 0;

#ifdef _WINDOWS
	return fread_s(outData, bytesToRead, 1, bytesToRead, (FILE*)file);
#else
	return fread(outData, 1, bytesToRead, (FILE*)file);
#endif
}

static size_t write(HFile file, void* data, size_t bytesToWrite)
{
	if (!file || !data || bytesToWrite == 0)
		return 0;

	return fwrite(data, 1, bytesToWrite, (FILE*)file);
}

static void close(HFile file)
{
	if (!file)
		return;

	fclose((FILE*)file);
}

static bool seek(HFile file, FileSeekMode mode, size_t pos)
{
	if (!file)
		return false;

	int m = 0;

	if (mode == FileSeekMode::Set) m = SEEK_SET;
	if (mode == FileSeekMode::End) m = SEEK_END;
	if (mode == FileSeekMode::Current) m = SEEK_CUR;

#ifdef _WIN64
	return 0 == _fseeki64((FILE*)file, pos, m);
#else
	return 0 == fseek((FILE*)file, pos, m);
#endif
}

static size_t tell(HFile file)
{
	if (!file)
		return (size_t)-1;

#ifdef _WIN64
	auto pos = _ftelli64((FILE*)file);
#else
	auto pos = ftell((FILE*)file);
#endif

	return pos < 0 ? (size_t)-1 : (size_t)pos;
}

void initStdioFileIO(Services& services)
{
	services.open = open;
	services.read = read;
	services.write = write;
	services.close = close;
	services.seek = seek;
	services.tell = tell;
}

void shutdownStdioFileIO(Services& services)
{
	services.open = nullptr;
	services.read = nullptr;
	services.write = nullptr;
	services.close = nullptr;
	services.seek = nullptr;
	services.tell = nullptr;
}

}
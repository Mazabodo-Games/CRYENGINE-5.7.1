# Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
# Anyone interested is welcome to use and improve it.

#START-FILE-LIST
# ProjectPackager Sandbox Plugin

start_sources()
sources_platform(ALL)
add_sources("NoUberFile"
	SOURCE_GROUP "Root"
		"ProjectPackagerPlugin.h"
		"ProjectPackagerPlugin.cpp"
		"ProjectPackagerWindow.h"
		"ProjectPackagerWindow.cpp"
		"PackagingWorker.h"
		"PackagingWorker.cpp"
		"PakCreator.h"
		"PakCreator.cpp"
		"StdAfx.h"
		"StdAfx.cpp"
	SOURCE_GROUP "minizip"
		"../../../SDKs/zlib-1.2.11/contrib/minizip/zip.c"
		"../../../SDKs/zlib-1.2.11/contrib/minizip/ioapi.c"
		"../../../SDKs/zlib-1.2.11/contrib/minizip/iowin32.c"
	SOURCE_GROUP "zlib"
		"../../../SDKs/zlib-1.2.11/adler32.c"
		"../../../SDKs/zlib-1.2.11/compress.c"
		"../../../SDKs/zlib-1.2.11/crc32.c"
		"../../../SDKs/zlib-1.2.11/deflate.c"
		"../../../SDKs/zlib-1.2.11/inffast.c"
		"../../../SDKs/zlib-1.2.11/inflate.c"
		"../../../SDKs/zlib-1.2.11/inftrees.c"
		"../../../SDKs/zlib-1.2.11/trees.c"
		"../../../SDKs/zlib-1.2.11/uncompr.c"
		"../../../SDKs/zlib-1.2.11/zutil.c"
)

end_sources()
#END-FILE-LIST

CryEditorPlugin(ProjectPackager PCH "StdAfx.cpp" SOLUTION_FOLDER "Sandbox/Plugins")

target_include_directories(${THIS_PROJECT} PRIVATE
	"../../../SDKs/zlib-1.2.11"
	"../../../SDKs/zlib-1.2.11/contrib/minizip"
)

# Silence zlib/minizip warnings we can't control
target_compile_options(${THIS_PROJECT} PRIVATE
	$<$<C_COMPILER_ID:MSVC>:/wd4131 /wd4244 /wd4100 /wd4127>
	$<$<CXX_COMPILER_ID:MSVC>:/wd4244 /wd4100>
)


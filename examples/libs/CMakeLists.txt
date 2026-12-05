add_subdirectory(freetype)

option(JSONCPP_WITH_TESTS OFF)
option(JSONCPP_WITH_POST_BUILD_UNITTEST OFF)
option(JSONCPP_WITH_EXAMPLE OFF)
add_subdirectory(jsoncpp)

#add_subdirectory(nativefiledialog)
add_subdirectory(sdl)
#add_subdirectory(stb)
#add_subdirectory(utfcpp)

# group the third party targets under libs solution folders, the examples stay at the solution root
if(MSVC)
	set_property(GLOBAL PROPERTY USE_FOLDERS ON)

	function(set_libs_solution_folder folder)
		foreach(target ${ARGN})
			if(TARGET ${target})
				set_target_properties(${target} PROPERTIES FOLDER "libs/${folder}")
			endif()
		endforeach()
	endfunction()

	set_libs_solution_folder(freetype freetype freetype-interface)
	set_libs_solution_folder(jsoncpp jsoncpp_lib jsoncpp_static jsoncpp_object)
	set_libs_solution_folder(sdl SDL3-shared SDL3-static SDL3_test SDL_uclibc SDL3_Headers SDL3__Jar uninstall)
endif(MSVC)

set(ThirdParty_Libs)
set(ThirdParty_IncludeDirs)

# Quiet through the log level, not through an override of message(): a function is global, so the override also
# wrapped every message() of a project that adds this one (its lists lost their separators, and a parent with an
# override of its own recursed without end) and swallowed the FATAL_ERRORs of the subdirectory it silenced.
macro(quiet_add_subdirectory Subdir)
    set(MessageLogLevel "${CMAKE_MESSAGE_LOG_LEVEL}")
    set(CMAKE_MESSAGE_LOG_LEVEL ERROR)
    add_subdirectory(${Subdir})
    set(CMAKE_MESSAGE_LOG_LEVEL "${MessageLogLevel}")
endmacro()

###############
#   glslang   #
###############
if (USE_GLSLANG)
    set(Glslang_Root ${CMAKE_CURRENT_SOURCE_DIR}/glslang)

    set(ENABLE_GLSLANG_BINARIES OFF) # Do not build glslang binaries
    #set(ENABLE_SPVREMAPPER OFF "Do not build SPIRV remapper")
    #set(ENABLE_SPIRV OFF "Do not build SPIRV")
    set(ENABLE_HLSL OFF) # Do not build HLSL
    set(ENABLE_CTEST OFF)
    set(ENABLE_GLSLANG_JS OFF)
    set(ENABLE_OPT OFF)
    set(GLSLANG_ENABLE_INSTALL OFF)
    set(GLSLANG_TESTS OFF)
    
    #find_package(glslang CONFIG REQUIRED GLOBAL)

    quiet_add_subdirectory(${Glslang_Root})
	#add_subdirectory(glslang)
	
	#set(ThirdParty_IncludeDirs ${Glslang_Root})

    #group_targets(TARGETS_PATH ${Glslang_Root})

    list(APPEND ThirdParty_Libs 
		glslang
        SPIRV
        glslang-default-resource-limits)
endif ()

set(ThirdParty_Libs ${ThirdParty_Libs} PARENT_SCOPE)
set(ThirdParty_IncludeDirs ${ThirdParty_IncludeDirs} PARENT_SCOPE)

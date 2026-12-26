cmake_minimum_required(VERSION 3.22)
project(macro_test LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include stdlib.h>")
include(FetchContent)
FetchContent_Declare(preloader_android
    GIT_REPOSITORY https://github.com/LiteLDev/preloader-android.git
        GIT_TAG cc08b40a31471d3e2dedb267f5f17b28da2b0604)
FetchContent_MakeAvailable(preloader_android)

add_library(macro_test SHARED main.cpp)
target_link_libraries(macro_test PRIVATE preloader log)

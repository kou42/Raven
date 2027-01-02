# ANS07: Raven::AnimationCPU。CMakeLists.txtから、RAVEN_BUILD_ANIMATION_STANDALONEが有効なときだけ読み込む。
# Root.slnは同じソースをRaven.Runtimeへ直接ビルドし、このライブラリをリンクしない。両者を同じ実行ファイルへ混ぜない。
include("${CMAKE_CURRENT_LIST_DIR}/RavenAnimationSources.cmake")

set(raven_animation_include_root "${CMAKE_CURRENT_SOURCE_DIR}/Root/Root")
set(raven_animation_sources ${RAVEN_ANIMATION_STANDALONE_SOURCES})
list(TRANSFORM raven_animation_sources PREPEND "${raven_animation_include_root}/Raven/")

add_library(RavenAnimationCPU STATIC ${raven_animation_sources})
add_library(Raven::AnimationCPU ALIAS RavenAnimationCPU)
target_compile_features(RavenAnimationCPU PUBLIC cxx_std_23)
set_target_properties(RavenAnimationCPU PROPERTIES
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
target_include_directories(RavenAnimationCPU PUBLIC "$<BUILD_INTERFACE:${raven_animation_include_root}>")
if(MSVC)
    # RavenPhysicsCPUと同じ設定にし、両方をリンクする利用側で文字コードと型の配置が食い違わないようにする。
    target_compile_options(RavenAnimationCPU PUBLIC /utf-8)
    target_compile_definitions(RavenAnimationCPU PUBLIC NOMINMAX _ENABLE_EXTENDED_ALIGNED_STORAGE)
endif()

if(RAVEN_ANIMATION_INSTALL)
    include("${CMAKE_CURRENT_LIST_DIR}/RavenAnimationInstall.cmake")
endif()

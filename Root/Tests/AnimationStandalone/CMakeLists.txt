function(raven_animation_test target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE Raven::AnimationCPU)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES TIMEOUT 120)
endfunction()

# 既存テストは変更せず、実体を Raven::AnimationCPU からリンクする。
set(raven_animation_tests "${raven_animation_include_root}/Raven/Animation/Tests")
raven_animation_test(AnimationStandaloneSelfTests
    SelfTestsMain.cpp
    "${raven_animation_tests}/AnimationSystemSelfTests.cpp"
    "${raven_animation_tests}/BlendTreeRuntimeSelfTests.cpp"
    "${raven_animation_tests}/PoseInertializerSelfTests.cpp"
)
# 一部のテストはassertで判定するため、Releaseでも有効にする。ライブラリ本体はReleaseのまま検証する。
target_compile_options(AnimationStandaloneSelfTests PRIVATE $<IF:$<BOOL:${MSVC}>,/UNDEBUG,-UNDEBUG>)

# 通常の静的リンクで参照しないオブジェクトの未解決記号も検出する。
add_executable(AnimationStandaloneWholeArchive Consumer/ExternalConsumer.cpp)
target_link_libraries(AnimationStandaloneWholeArchive PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,Raven::AnimationCPU>"
)
set_target_properties(AnimationStandaloneWholeArchive PROPERTIES CXX_EXTENSIONS OFF)
add_test(NAME AnimationStandaloneWholeArchive COMMAND AnimationStandaloneWholeArchive)
set_tests_properties(AnimationStandaloneWholeArchive PROPERTIES TIMEOUT 120)

# ヘッダーごとに別の翻訳単位を生成し、他のincludeに偶然依存しないことを確認する。
set(header_checks)
foreach(header IN LISTS RAVEN_ANIMATION_STANDALONE_HEADERS)
    string(REPLACE "/" "_" name "${header}")
    set(source "${CMAKE_CURRENT_BINARY_DIR}/headers/${name}.cpp")
    file(GENERATE OUTPUT "${source}" CONTENT "#include \"Raven/${header}\"\n")
    list(APPEND header_checks "${source}")
endforeach()
add_library(AnimationStandaloneHeaderChecks OBJECT ${header_checks})
target_link_libraries(AnimationStandaloneHeaderChecks PRIVATE Raven::AnimationCPU)
set_target_properties(AnimationStandaloneHeaderChecks PROPERTIES CXX_EXTENSIONS OFF)

# 両方のライブラリがCoreの一部（HeapAllocatorなど）を含むため、同時にリンクできることを確認する。
if(TARGET RavenPhysicsCPU)
    raven_animation_test(AnimationStandaloneWithPhysics WithPhysicsTests.cpp)
    target_link_libraries(AnimationStandaloneWithPhysics PRIVATE Raven::PhysicsCPU)
endif()

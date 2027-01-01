add_library(mtb_fighting STATIC fight.cpp)
target_compile_features(mtb_fighting PUBLIC cxx_std_20)
target_include_directories(mtb_fighting PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mtb_fighting PUBLIC mtbx45)
target_link_libraries(mtb_generate PRIVATE mtb_fighting)
if(BUILD_TESTING AND MTB_SAVE_FULL)
  add_executable(fight_check check.cpp)
  target_link_libraries(fight_check PRIVATE mtb_fighting)
  set(cases
    Registry FormatV9 AtomicStart InvalidRules PlayerLimits
    Roster Trio Six BenchOwner Reset
    Clock TickOrder InvalidInput InputDelay DuplicateHit
    Stable Pro Evolution Contact Checkpoint
    Plane Lane FreeRoam Wall Reach
    Jab Special Guard Parry Grapple
    Slots Rollback Boundary Escape Replay
    Native LocalAI Hybrid Prior CorrectionLearning
    Budget Wave32 Wave64 Soak Corruption
    CounterWindow Interrupt RoundEnd RouteMatrix)
  set(i 0)
  foreach(label IN LISTS cases)
    math(EXPR i "${i}+1")
    add_test(NAME Fight_V${i}_${label} COMMAND fight_check ${i})
  endforeach()
  add_test(NAME Fight_V50_MasterHost COMMAND mtbstudiox_pro --master80 --fight50 hybrid evolution 3d 240)
endif()

cmake_minimum_required(VERSION 3.20)
project(StonePotatoesInstallConsumer LANGUAGES CXX)

find_package(StonePotatoes CONFIG REQUIRED)

add_executable(StonePotatoesConsumer main.cpp)
target_link_libraries(StonePotatoesConsumer PRIVATE
    StonePotatoes::CppAPI
    StonePotatoes::Core
    StonePotatoes::ECS
    StonePotatoes::Physics
    StonePotatoes::Civilization
    StonePotatoes::Networking
    StonePotatoes::Game
    StonePotatoes::Data
)
target_compile_features(StonePotatoesConsumer PRIVATE cxx_std_20)

add_executable(StonePotatoesCivilizationScenario civilization_scenario.cpp)
target_link_libraries(StonePotatoesCivilizationScenario PRIVATE
    StonePotatoes::Civilization)
target_compile_features(StonePotatoesCivilizationScenario PRIVATE cxx_std_20)

 cmake_minimum_required(VERSION 3.20)
 project(ex3a C)

 set(CMAKE_C_STANDARD 99)
 add_compile_options(-Wall -Wextra -Wvla)

 add_executable(tweets_generator tweets_generator.c markov_chain.c linked_list.c)
 # lets the program find shakespeare_clean.txt from any working directory
 target_compile_definitions(tweets_generator PRIVATE DATA_DIR="${CMAKE_SOURCE_DIR}")

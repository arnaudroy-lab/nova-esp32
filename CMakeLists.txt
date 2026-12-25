cmake_minimum_required(VERSION 3.16)

# Numéro comparé aux releases GitHub : à augmenter avant chaque publication, tag « v<numéro> ».
set(PROJECT_VER "1.1.3")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(nova_dot)

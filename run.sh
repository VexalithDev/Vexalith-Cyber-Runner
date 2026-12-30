#!/bin/bash
g++ -std=c++20 -O3 -Wall src/main.cpp $(sdl2-config --cflags --libs) -o vexalith-cyber-runner && ./vexalith-cyber-runner &

X="-std=gnu++20 -O2 -w -fpermissive -march=x86-64-v2 -ffp-contract=off -fno-strict-aliasing -I../../../tools/XenonRecomp/thirdparty/simde/simde -I../../../tools/XenonRecomp/thirdparty/simde -I../../../tools/XenonRecomp/thirdparty -I../../../tools/XenonRecomp/XenonUtils"
g++ $X $1.cpp -o $1.exe

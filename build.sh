set -e
CXX=llvm-mingw-20240619-ucrt-ubuntu-20.04-x86_64/bin/x86_64-w64-mingw32-clang++
WINDRES=llvm-mingw-20240619-ucrt-ubuntu-20.04-x86_64/bin/x86_64-w64-mingw32-windres
GCC=qt/Tools/mingw1310_64
QT=qt/6.7.3/mingw_64
$WINDRES app.rc -O coff -o app_res.o
$CXX -std=c++17 -O2 -mwindows -w -nostdinc++ \
 -I$GCC/lib/gcc/x86_64-w64-mingw32/13.1.0/include/c++ \
 -I$GCC/lib/gcc/x86_64-w64-mingw32/13.1.0/include/c++/x86_64-w64-mingw32 \
 -I$QT/include -I$QT/include/QtCore -I$QT/include/QtGui -I$QT/include/QtWidgets -I$QT/include/QtNetwork \
 main.cpp qrc.cpp app_res.o -o api接口_new.exe \
 -L$QT/lib -L$GCC/lib/gcc/x86_64-w64-mingw32/13.1.0 -L$GCC/x86_64-w64-mingw32/lib \
 -lQt6Widgets -lQt6Gui -lQt6Network -lQt6Core \
 $GCC/lib/gcc/x86_64-w64-mingw32/13.1.0/libstdc++.dll.a -lgcc_s -lwinpthread
echo BUILD_OK
llvm-mingw-20240619-ucrt-ubuntu-20.04-x86_64/bin/x86_64-w64-mingw32-objdump -p api接口_new.exe | grep "DLL Name"
ls -l api接口_new.exe

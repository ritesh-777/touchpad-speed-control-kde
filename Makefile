# Needs a C++20 compiler and the libsystemd headers (libsystemd-dev or systemd-devel).
# "make kcm" (the page in System Settings) also needs the headers of Qt 6 and KDE
# Frameworks 6: kcmutils, coreaddons, config and i18n.
CXXFLAGS ?= -Os
FLAGS = -std=c++20 -Wall -Wextra -ffunction-sections
SYSTEMD ?= $(shell pkg-config --cflags --libs libsystemd 2>/dev/null || echo -lsystemd)
BIN = touchpad-speed-control-kde

$(BIN): src/main.cpp src/core.hpp src/measure.hpp src/shift.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) -o $@ src/main.cpp $(LDFLAGS) -Wl,--gc-sections,--as-needed $(SYSTEMD)

# The page in System Settings. QT_TOOLS holds moc and rcc.
QT_TOOLS ?= $(shell pkg-config --variable=libexecdir Qt6Core 2>/dev/null || echo /usr/lib/qt6/libexec)
QT ?= $(shell pkg-config --cflags --libs Qt6Quick)
KF ?= /usr/include/KF6
KCM = kcm/kcm_touchpadspeedcontrol.so
KCM_QML = kcm/main.qml applet/contents/ui/Service.qml

kcm: $(KCM)

$(KCM): kcm/plugin.cpp kcm/kcm_touchpadspeedcontrol.json kcm/page.qrc $(KCM_QML)
	$(QT_TOOLS)/moc -DQT_PLUGIN $(foreach d,KCoreAddons KCMUtils KCMUtilsQuick KCMUtilsCore,-I$(KF)/$(d)) -o kcm/plugin.moc kcm/plugin.cpp
	$(QT_TOOLS)/rcc -name kcm_touchpadspeedcontrol -o kcm/page.cpp kcm/page.qrc
	$(CXX) -shared -fPIC -DQT_PLUGIN $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) -Ikcm \
		$(foreach d,KCoreAddons KCMUtils KCMUtilsQuick KCMUtilsCore KConfigCore KI18n,-I$(KF)/$(d)) \
		-o $@ kcm/plugin.cpp kcm/page.cpp $(LDFLAGS) -Wl,--as-needed $(QT) -lKF6KCMUtilsQuick -lKF6CoreAddons

test: tests/run
	tests/run

tests/run: tests/test.cpp src/core.hpp src/shift.hpp
	$(CXX) $(CXXFLAGS) $(FLAGS) -o $@ tests/test.cpp

clean:
	rm -f $(BIN) tests/run $(KCM) kcm/plugin.moc kcm/page.cpp

.PHONY: test clean kcm

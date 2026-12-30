Name:           touchpad-speed-control-kde
Version:        @VERSION@
Release:        1%{?dist}
Summary:        Same touchpad scroll speed in every app on KDE Plasma
License:        GPL-3.0-or-later
URL:            https://github.com/ritesh-777/touchpad-speed-control-kde
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  gcc-c++, make, pkgconfig(libsystemd), pkgconfig(Qt6Quick), qt6-rpm-macros
BuildRequires:  cmake(KF6KCMUtils), cmake(KF6CoreAddons), cmake(KF6Config), cmake(KF6I18n)
Requires:       kwin, plasma-workspace

%description
Chromium, GTK and Qt apps scroll very different distances for the same
finger movement. This matches them to one speed that you choose.

%prep
%autosetup

%build
%make_build touchpad-speed-control-kde kcm

%install
bash packaging/files.sh %{buildroot} %{_qt6_plugindir}
# The same file "dnf copr enable" makes, so an rpm from GitHub also gets updates.
install -Dm644 packaging/copr.repo %{buildroot}%{_sysconfdir}/yum.repos.d/_copr:copr.fedorainfracloud.org:ritesh-777:touchpad-speed-control-kde.repo

%check
make test

%post
systemctl --global enable touchpad-speed-control-kde.service || :

%preun
if [ $1 -eq 0 ]; then
@STOP@
fi

%files
%license LICENSE
%doc README.md
%config(noreplace) %{_sysconfdir}/yum.repos.d/_copr:copr.fedorainfracloud.org:ritesh-777:touchpad-speed-control-kde.repo
%{_bindir}/touchpad-speed-control-kde
/usr/lib/touchpad-speed-control-kde/
/usr/lib/systemd/user/touchpad-speed-control-kde.service
%{_qt6_plugindir}/plasma/kcms/systemsettings/kcm_touchpadspeedcontrol.so
%{_datadir}/plasma/plasmoids/io.github.ritesh777.touchpadspeedcontrol/
%{_datadir}/applications/touchpad-speed-control-kde.desktop
%{_datadir}/applications/touchpad-speed-control-kde-service.desktop

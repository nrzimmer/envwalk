%global debug_package %{nil}

Name:           envwalk
Version:        0.4
Release:        1%{?dist}
Summary:        Per-directory .env loader for zsh and bash

License:        MIT
URL:            https://github.com/nrzimmer/envwalk
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  binutils
BuildRequires:  libasan
BuildRequires:  libubsan

%description
envwalk automatically loads and unloads .env files when entering or
leaving an allowed directory, for the zsh and bash shells.

%prep
%setup -q

%build
make release

%check
make test

%install
install -Dm755 envwalk %{buildroot}%{_bindir}/%{name}

%files
%{_bindir}/%{name}

%changelog
* Sat Dec 26 2026 Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - 0.4-1
- build: fix the Arch and Fedora packages and the release script
- fix: treat .env values as text and restore previous variables
- fix: never lose the allowlist or allow the wrong folder
- fix: honour the path given to allow and deny
- fix: use the real executable path in the shell hooks
- docs: update README for Fedora packaging and test count

* Wed Jun 24 2026 Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - 0.4-0
- add Fedora RPM packaging
- make memory-safe and run tests under sanitizers
- create missing config and tolerate allowed dirs without .env
- plug Path/Variables leaks via Defer ownership
- make release target actually use CFLAGS_RELEASE

* Thu Apr 23 2026 Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - 0.3-3
- fix stack trace
- run tests with debug and release configuration

* Thu Apr 23 2026 Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - 0.3-2
- better function to get current path

* Fri Apr 17 2026 Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - 0.3-1
- fix ubuntu packaging && GCC 13 support
- update readme

* Thu Apr 16 2026 Natanael Rodrigo Zimmer <nrzimmer@gmail.com> - 0.2-1
- Initial release.

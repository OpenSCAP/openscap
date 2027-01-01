Summary: Test package missing
Name: missing
Version: 1.0
Release: 1
Group: Testing
License: GPLv2+
BuildArch: noarch

%description
Test package with a file that is deleted after the installation.

%prep
mkdir -p %{buildroot}%{_sysconfdir}
echo "present" > %{buildroot}%{_sysconfdir}/missing_test_present
echo "deleted" > %{buildroot}%{_sysconfdir}/missing_test_deleted

%files
%{_sysconfdir}/missing_test_present
%config %{_sysconfdir}/missing_test_deleted

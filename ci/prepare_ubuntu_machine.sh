# Exit immediately if a command exits with a non-zero status.
# cppforge-sync
set -e
set -o pipefail

if ((EUID != 0)); then
  echo "Rerunning as root - current Effective UID = ${EUID}"
  id
  sudo bash $0 $*
  exit 0
fi

# Install build pre-requisites.
apt-get update && \
apt-get install --yes --no-install-recommends --quiet \
    build-essential \
    gnupg \
    lsb-release \
    software-properties-common

CLANG_VERSION=23

UBUNTU_CODENAME=$(lsb_release --codename --short)
UBUNTU_VERSION=$(lsb_release --release --short)

# Configure package repository for clang toolchain.
sudo mkdir -p -m 755 /etc/apt/keyrings
wget -qO- https://apt.llvm.org/llvm-snapshot.gpg.key | sudo gpg --dearmor -o /etc/apt/keyrings/llvm-snapshot.gpg
echo "deb [signed-by=/etc/apt/keyrings/llvm-snapshot.gpg] http://apt.llvm.org/${UBUNTU_CODENAME}/ llvm-toolchain-${UBUNTU_CODENAME}-${CLANG_VERSION} main" >> /etc/apt/sources.list

# CMake repositoryn for latest cmake
wget -qO- https://apt.kitware.com/keys/kitware-archive-latest.asc | sudo gpg --dearmor -o /etc/apt/keyrings/kitware-archive-latest.gpg
echo "deb [signed-by=/etc/apt/keyrings/kitware-archive-latest.gpg] https://apt.kitware.com/ubuntu/ ${UBUNTU_CODENAME} main" >> /etc/apt/sources.list

echo "-- Configure package repository for gcc toolchain"
# https://wiki.ubuntu.com/ToolChain
# Required for providing latest stl headers (libstdc++-)
add-apt-repository --yes --no-update "ppa:ubuntu-toolchain-r/test"

# Install build pre-requisites.
# llvm-ar and llvm-ranlib are needed if the compiler is clang
apt-get update && \
apt-get install --yes --no-install-recommends --quiet \
    g++-13 clang-${CLANG_VERSION} clang-format-${CLANG_VERSION} \
    libc++-${CLANG_VERSION}-dev libc++abi-${CLANG_VERSION}-dev \
    llvm-${CLANG_VERSION} cmake flex bison gettext \


update-alternatives --install /usr/bin/cc cc /usr/bin/clang-${CLANG_VERSION} 100
update-alternatives --install /usr/bin/c++ c++ /usr/bin/clang++-${CLANG_VERSION} 100

# Print out tool version info
for tool in cmake cc gcc g++ clang-${CLANG_VERSION}; do
  echo .
  echo "-- ${tool} version"
  command -v ${tool}
  ${tool} --version
done
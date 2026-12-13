#!/bin/bash

# Script for building AROS from the GIT repository

# Currently only a limited amount of Linux distros is supported.
# If you improve this script, send modifications back to me, please.
# Matthias Rustler, mailto:mrustler@gmx.de

# This script is public domain. Use it at your own risk.

# $VER: gimmearos.sh 1.17 (12.12.2026)

curdir="`pwd`"
srcdir="aros-src"
portsdir="$HOME/aros-ports-src"
makeopts="-j3 -s"
configopts="--enable-ccache --with-portssources=$portsdir"

install_pkg()
{
    if [ $# -ne 2 ]
    then
        echo "install_pkg() needs 2 arguments"
        exit 100
    fi
    echo -e "\nInstalling " $2
    sudo $1 $2
    if [ $? -ne 0 ]
    then
        echo -e "\n    install failed. Script cancelled."
        exit 100
    fi
}


echo -e "\n\n\n\n\n"
echo -e "***********************************************"
echo -e "* Script for downloading and building of AROS *"
echo -e "***********************************************"
echo -e "\n\n"
echo -e "*********************************"
echo -e "* Step 1: install prerequisites *"
echo -e "*********************************"
echo -e "The build system needs some packages to do its job."
echo -e "If you are asked for a password enter you admin password."
echo -e "\n1 .. Get packages with apt-get for Debian and similar (e.g. Ubuntu)"
echo -e "     for building 32-bit AROS on 32-bit Linux or 64-bit-AROS on 64-bit-Linux"
echo -e "2 .. As 1) but with additional packages for building 32-bit AROS"
echo -e "     on 64-bit Linux"
echo -e "3 .. Get packages with yum for Fedora"
echo -e "4 .. Get packages with pacman for Arch"
echo -e "5 .. Get packages with zypper for openSuse"
echo -e "6 .. As 5) but with additional packages for building 32-bit AROS"
echo -e "     on 64-bit Linux"
echo -e "9 .. Skip this step"
echo -e "0 .. Exit"

echo -e "\nEnter number and press <Enter>:"

read input
case "$input" in
    1 ) echo -e "\nInstalling prerequisites with apt-get..."
        install_pkg "apt-get install" git-core
        install_pkg "apt-get install" gcc
        install_pkg "apt-get install" g++
        install_pkg "apt-get install" make
        install_pkg "apt-get install" cmake
        install_pkg "apt-get install" gawk
        install_pkg "apt-get install" bison
        install_pkg "apt-get install" flex
        install_pkg "apt-get install" bzip2
        install_pkg "apt-get install" netpbm
        install_pkg "apt-get install" autoconf
        install_pkg "apt-get install" automake
        install_pkg "apt-get install" libc6-dev
        install_pkg "apt-get install" liblzo2-dev
        install_pkg "apt-get install" libpng-dev
        install_pkg "apt-get install" byacc
        install_pkg "apt-get install" python-mako
        ;;

    2 ) echo -e "\nInstalling prerequisites with apt-get..."
        install_pkg "apt-get install" git-core
        install_pkg "apt-get install" gcc
        install_pkg "apt-get install" g++
        install_pkg "apt-get install" make
        install_pkg "apt-get install" cmake
        install_pkg "apt-get install" gawk
        install_pkg "apt-get install" bison
        install_pkg "apt-get install" flex
        install_pkg "apt-get install" bzip2
        install_pkg "apt-get install" netpbm
        install_pkg "apt-get install" autoconf
        install_pkg "apt-get install" automake
        install_pkg "apt-get install" libc6-dev
        install_pkg "apt-get install" liblzo2-dev
        install_pkg "apt-get install" libpng-dev
        install_pkg "apt-get install" byacc
        install_pkg "apt-get install" python-mako

        ;;

    3 ) echo -e "\nInstalling prerequisites with yum..."
        install_pkg "yum install" git-core
        install_pkg "yum install" gcc
        install_pkg "yum install" gawk
        install_pkg "yum install" bison
        install_pkg "yum install" flex
        install_pkg "yum install" bzip2
        install_pkg "yum install" netpbm
        install_pkg "yum install" autoconf
        install_pkg "yum install" automake
        install_pkg "yum install" libX11-devel
        install_pkg "yum install" glibc-devel
        install_pkg "yum install" lzo-devel
        ;;

    4 ) echo -e "\nInstalling prerequisites with pacman.."
        echo -e "\nUpdating the List of software"
        echo -e "\nEnter sudo password"
        sudo pacman -Sy
        install_pkg "pacman --needed --noconfirm -S" git-core
        install_pkg "pacman --needed --noconfirm -S" gcc
        install_pkg "pacman --needed --noconfirm -S" gawk
        install_pkg "pacman --needed --noconfirm -S" bison
        install_pkg "pacman --needed --noconfirm -S" flex
        install_pkg "pacman --needed --noconfirm -S" bzip2
        install_pkg "pacman --needed --noconfirm -S" netpbm
        install_pkg "pacman --needed --noconfirm -S" autoconf
        install_pkg "pacman --needed --noconfirm -S" automake
        #it appears as though the libx11-dev,libc6-dev,liblzo2-dev is not needed on arch
        ;;

    5 ) echo -e "\nInstalling prerequisites with zypper..."
        # tools
        install_pkg "zypper --non-interactive install" git-core
        install_pkg "zypper --non-interactive install" gcc
        install_pkg "zypper --non-interactive install" gcc-c++
        install_pkg "zypper --non-interactive install" make
        install_pkg "zypper --non-interactive install" gawk
        install_pkg "zypper --non-interactive install" bison
        install_pkg "zypper --non-interactive install" flex
        install_pkg "zypper --non-interactive install" bzip2
        install_pkg "zypper --non-interactive install" netpbm
        install_pkg "zypper --non-interactive install" autoconf
        install_pkg "zypper --non-interactive install" automake
        install_pkg "zypper --non-interactive install" patch
        install_pkg "zypper --non-interactive install" cmake
        install_pkg "zypper --non-interactive install" gperf
        install_pkg "zypper --non-interactive install" perl-Switch
        install_pkg "zypper --non-interactive install" byacc

        # libs
        install_pkg "zypper --non-interactive install" libXxf86vm1

        #devel
        install_pkg "zypper --non-interactive install" libX11-devel
        install_pkg "zypper --non-interactive install" glibc-devel
        install_pkg "zypper --non-interactive install" libpng12-devel
        ;;

    6 ) echo -e "\nInstalling prerequisites with zypper..."
        # tools
        install_pkg "zypper --non-interactive install" git-core
        install_pkg "zypper --non-interactive install" gcc
        install_pkg "zypper --non-interactive install" gcc-c++
        install_pkg "zypper --non-interactive install" make
        install_pkg "zypper --non-interactive install" gawk
        install_pkg "zypper --non-interactive install" bison
        install_pkg "zypper --non-interactive install" flex
        install_pkg "zypper --non-interactive install" bzip2
        install_pkg "zypper --non-interactive install" netpbm
        install_pkg "zypper --non-interactive install" autoconf
        install_pkg "zypper --non-interactive install" automake
        install_pkg "zypper --non-interactive install" patch
        install_pkg "zypper --non-interactive install" cmake
        install_pkg "zypper --non-interactive install" gperf
        install_pkg "zypper --non-interactive install" perl-Switch
        install_pkg "zypper --non-interactive install" byacc

        # libs
        install_pkg "zypper --non-interactive install" libXxf86vm1

        #devel
        install_pkg "zypper --non-interactive install" libX11-devel
        install_pkg "zypper --non-interactive install" glibc-devel
        install_pkg "zypper --non-interactive install" libpng12-devel

        # 32-bit support
        install_pkg "zypper --non-interactive install" gcc-32bit
        install_pkg "zypper --non-interactive install" gcc-c++-32bit
        install_pkg "zypper --non-interactive install" glibc-devel-32bit
        install_pkg "zypper --non-interactive install" libXxf86vm1-32bit
        ;;

    0 ) exit 0
        ;;
esac


input=""
until [ "$input" = "9" ]
do
    cd "$curdir"

    echo -e "\n\n\n\n\n"
    echo -e "******************************************************"
    echo -e "* Step 2: get the sources from the GITHUB repository *"
    echo -e "******************************************************"
    echo -e   "1 .. Get AROS core (required)"
    echo -e   "2 .. Get contrib (optional)"
    echo -e   "3 .. Get ports source (optional, needs contrib)"
    echo -e   "4 .. Get documentation source (optional)"
    echo -e   "5 .. Get binaries (wallpapers, logos etc.) (optional)"
    echo -e "\n9 .. Go to next step"
    echo -e   "0 .. Exit"

    echo -e "\nEnter number and press <Enter>:"

    read input
    case "$input" in
        1 ) echo -e "\nGetting AROS V1 core with Git...\n"
            git clone --recurse-submodules https://github.com/CopperlineHQ/AROS_ROM.git "$srcdir"
            cd "$srcdir"
            git submodule update --init --recursive
            ;;
        2 ) echo -e "\nGetting contrib V1 with Git...\n"
            git clone https://github.com/aros-development-team/contrib.git "$srcdir/contrib"
            cd "$srcdir/contrib"
            git submodule update --init --recursive
            ;;
        3 ) echo -e "\nGetting ports V1 with Git...\n"
            git clone https://github.com/aros-development-team/ports.git "$srcdir/ports"
            cd "$srcdir/ports"
            git submodule update --init --recursive
            ;;
        4 ) echo -e "\nGetting documentation V1 with Git...\n"
            git clone https://github.com/aros-development-team/documentation.git "$srcdir/documentation"
            cd "$srcdir/documentation"
            git submodule update --init --recursive
            ;;
        5 ) echo -e "\nGetting binaries V1 with Git...\n"
            git clone https://github.com/aros-development-team/binaries.git "$srcdir/binaries"
            cd "$srcdir/binaries"
            git submodule update --init --recursive
            ;;

        0 ) exit 0
            ;;
    esac
done


input=""
until [ "$input" = "9" ]
do
    cd "$curdir"

    echo -e "\n\n\n\n\n"
    echo -e "*********************"
    echo -e "* Step 3: configure *"
    echo -e "*********************"
    echo -e   "1 .. amiga-m68k   (32-bit)"
    echo -e "\n9 .. Go to next step"
    echo -e   "0 .. Exit"

    echo -e "\nEnter number and press <Enter>:"

    read input
    case "$input" in
        1 ) echo -e "\nConfiguring amiga-m68k V1...\n"
            mkdir -p "$portsdir"
            mkdir -p aros-amiga-m68k
            cd aros-amiga-m68k
            "../$srcdir/configure" --target=amiga-m68k --with-serial-debug=yes $configopts
            ;;

        0 ) exit 0
            ;;
    esac
done


input=""
until [ "$input" = "9" ]
do
    cd "$curdir"

    echo -e "\n\n\n\n\n"
    echo -e "*****************"
    echo -e "* Step 4: build *"
    echo -e "*****************"
    echo -e "\nYou can only build what you've already configured."
    echo -e   "1 .. amiga-m68k   (32-bit)"
    echo -e "\n9 .. Go to next step"
    echo -e   "0 .. Exit"
    echo -e "\nEnter number and press <Enter>:"

    read input
    case "$input" in
        1 ) echo -e "\nBuilding amiga-m68k V1...\n"
            cd aros-amiga-m68k
            make $makeopts
            make $makeopts contrib
            make $makeopts ports
            make $makeopts distfiles
            echo -e "\nIf everything went well AROS will be available"
            echo -e "in the directory aros-amiga-m68k/distfiles"
            ;;

        0 ) exit 0
            ;;
    esac
done

cd "$curdir"

exit 0

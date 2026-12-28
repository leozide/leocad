# About LeoCAD

LeoCAD is a CAD program for creating virtual LEGO(R) models. It's available
for free under the GNU Public License v2 and works on the Windows, Linux
and macOS Operating Systems.


# Installation

You can download the latest version of LeoCAD and its Parts Library from
the main website at https://www.leocad.org

It's recommended that you install the latest drivers for your video card
since LeoCAD uses OpenGL to take advantage of hardware acceleration for
rendering.

## LeoCAD for Windows

  Download the latest LeoCAD-Windows.exe to your computer, double click on
  the icon to launch the installer and follow the instructions.

## LeoCAD for macOS

  Download the latest LeoCAD-macOS.dmg to your computer, double click on
  the icon to open the archive, copy LeoCAD.app to your Applications folder
  and then launch it from there.

  The macOS release is not signed with an Apple Developer ID or notarized by
  Apple, so macOS may prevent it from opening. If macOS blocks LeoCAD, open
  System Settings -> Privacy & Security, then under Security, click Open
  Anyway for LeoCAD.

## LeoCAD for Linux

There are multiple ways to install LeoCAD on Linux.

* Snap Store
  
  You can find LeoCAD in your distribution's Snap Store. Alternatively, you
  can enter `sudo snap install leocad` to install it using the command line.

* AppImage

  Download the latest LeoCAD-Linux.AppImage, make the file executable
  (`chmod +x`) and run it.

* Flatpak

  You can also install LeoCAD releases as a Flatpak from Flathub:
    https://flathub.org/apps/details/org.leocad.LeoCAD

  Note: there might be a delay for new releases to appear there. If
  you have it already installed, it will be updated.

* From source

  If you prefer to compile LeoCAD yourself, go to the GitHub releases page
  at https://github.com/leozide/leocad/releases/latest and download the
  source archive from there. If you do not already have a Parts Library
  installed, you will need to download one and follow the installation
  instructions. More information on how to compile your own executable is
  available in the Documentation section of https://www.leocad.org


# Building Aids

To mirror one half of a model, or to see pieces that overlap or are loose, see [building-aids.md](building-aids.md).

To let LeoCAD suggest building steps for a model, and for how they are saved, see [building-steps.md](building-steps.md).

To make building instructions as a PDF file or on paper, see [instructions.md](instructions.md).

To open files of BrickLink Studio, order the parts of a model at BrickLink, or find the sets that contain a part, see [exchange.md](exchange.md).


# AI Assistants

LeoCAD has an optional MCP (Model Context Protocol) server that lets AI
assistants such as Claude build and change the model that is open in LeoCAD. It
is off by default and only available to programs on the same computer. See
[mcp.md](mcp.md) for how to enable it and connect a client.


# Online Resources

New users should read the online tutorial located at
https://www.leocad.org/docs/tutorial1.html to learn how to use LeoCAD.

- Website:
  https://www.leocad.org

- GitHub page:
  https://github.com/leozide/leocad

- Unstable builds:
  https://github.com/leozide/leocad/releases/tag/continuous


# Third Party Libraries

Official LeoCAD packages include external parts and connections libraries.

- LDraw Parts Library (CC BY 2.0):
  https://www.ldraw.org/

- LDCad Shadow Library (CC BY-SA 4.0):
  https://github.com/RolandMelkert/LDCadShadowLibrary


# Legal Disclaimer

LEGO(R) is a trademark of the LEGO Group of companies which does not sponsor,
authorize or endorse this software.

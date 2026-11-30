
<!-- Improved compatibility of back to top link: See: https://github.com/othneildrew/Best-README-Template/pull/73 -->
<a id="readme-top"></a>
<!--
*** Thanks for checking out the Best-README-Template. If you have a suggestion
*** that would make this better, please fork the repo and create a pull request
*** or simply open an issue with the tag "enhancement".
*** Don't forget to give the project a star!
*** Thanks again! Now go create something AMAZING! :D
-->



<!-- PROJECT SHIELDS -->
<!--
*** I'm using markdown "reference style" links for readability.
*** Reference links are enclosed in brackets [ ] instead of parentheses ( ).
*** See the bottom of this document for the declaration of the reference variables
*** for contributors-url, forks-url, etc. This is an optional, concise syntax you may use.
*** https://www.markdownguide.org/basic-syntax/#reference-style-links
-->
[![Contributors][contributors-shield]][contributors-url]
[![Forks][forks-shield]][forks-url]
[![Stargazers][stars-shield]][stars-url]
[![Issues][issues-shield]][issues-url]
[![project_license][license-shield]][license-url]



<!-- PROJECT LOGO -->
<br />
<div align="center">
  <a href="https://github.com/GXDE-OS/gxde-mail">
    <img src="./res/icons/app/icon.svg" alt="Logo" width="80" height="80">
  </a>

<h3 align="center">GXDE Mail</h3>

  <p align="center">
    The new email client for GXDE OS.
    <br />
    <a href="https://gxde.top/en/"><strong>Explore GXDE »</strong></a>
    <br />
    <br />
    <a href="https://github.com/GXDE-OS/gxde-mail/actions/">View CI Status</a>
    &middot;
    <a href="https://github.com/GXDE-OS/gxde-mail/issues/new">Report Bug</a>
    &middot;
    <a href="https://github.com/GXDE-OS/gxde-mail/issues/new">Request Feature</a>
  </p>
</div>


<!-- ABOUT THE PROJECT -->
## About The Project

[![Product Name Screen Shot][product-screenshot]](./doc/screenshot.png)

GXDE Mail is the new email client for GXDE OS, with built-in SMTP/IMAP and GNOME Online Account support.

<p align="right">(<a href="#readme-top">back to top</a>)</p>



### Built With
* Abseil
* MailSpringSync
* QtQuick
* GXTK7
* GXDE Bernese

<p align="right">(<a href="#readme-top">back to top</a>)</p>



<!-- GETTING STARTED -->
## Getting Started
This is a guide to build GXDE Mail.

### Prerequisites
You will need to have Qt6 (min. versio 6.8.0) installed.

If you do not have `GXTK7` or `GXDE Bernese` installed on your system, the two library will be 
automatically fetched from GXDE-OS's GitHub site and be linked statically.

### Installation

#### (For EMACS Flymake/clang users) Initialize Flymake/clang
```bash
$ cmake -S . -B build -G Ninja
$ ln -sf build/compile_commands.json compile_commands.json
```

Then reopen `emacs`.

#### Manual build (command line)

```bash
$ cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
$ cmake --build build
$ sudo cmake --install build
```

#### Debian Packaging

The build script is located at [./build-deb](./build-deb). It is a shell script used to generate install packages during debugging, making it easy to deploy and uninstall on a debugging machine.



First, modify the script permissions:

```bash
$ chmod a+x ./build-deb
```



Then the parameter help is as follows:

```bash
Usage: ./build-deb <options>

Options:
  -b, --binary          Build only the binary package (default behavior)
    -d, --install-deps    Install build dependencies first (reads debian/control), then build
    -c, --clean           Only clean build artifacts and exit
    -h, --help            Print help information
```



For the first build, it is recommended to run:

```bash
$ ./build-deb -d    # Install dependencies and build
```



After that, you no longer need to install dependencies:

```bash
$ ./build-deb    # Build directly
```



After building, clean up the intermediate artifacts:

```bash
$ ./build-deb -c
```


#### Archlinux packaging
```bash
$ cd arch
$ makepkg -si
```

<p align="right">(<a href="#readme-top">back to top</a>)</p>



<!-- USAGE EXAMPLES -->
## Usage
(Documentation work in progress...)

<p align="right">(<a href="#readme-top">back to top</a>)</p>



<!-- ROADMAP -->
## Roadmap
- [X] Avatar system.
- [X] Settings system.
- [X] Deepin25 packaging.

See the [open issues](https://github.com/GXDE-OS/gxde-mail/issues) for a full list of proposed features (and known issues).

<p align="right">(<a href="#readme-top">back to top</a>)</p>



<!-- CONTRIBUTING -->
## Contributing
Contributions are what make the open source community such an amazing place to learn, inspire, and create. Any contributions you make are **greatly appreciated**.

If you have a suggestion that would make this better, please fork the repo and create a pull request. You can also simply open an issue with the tag "enhancement".
Don't forget to give the project a star! Thanks again!

1. Fork the Project
2. Create your Feature Branch (`git checkout -b feature/AmazingFeature`)
3. Commit your Changes (`git commit -m 'Add some AmazingFeature'`)
4. Push to the Branch (`git push origin feature/AmazingFeature`)
5. Open a Pull Request

<p align="right">(<a href="#readme-top">back to top</a>)</p>

### Top contributors:

<a href="https://github.com/GXDE-OS/gxde-mail/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=GXDE-OS/gxde-mail" alt="contrib.rocks image" />
</a>



<!-- LICENSE -->
## License
- GXDE Mail is licensed under the *GNU General Public License, version 3 or (at
  your option) any later version*. Please go to [COPYING](./COPYING) to get a copy
  of the license.
- The third-party libraries, data and icons in GXDE Mail keep their own
  licenses. [NOTICE](./NOTICE) lists them, and their license texts are in
  [LICENSES](./LICENSES); see [lib/README.md](./lib/README.md) for where the
  vendored libraries come from and how they were changed.


<!-- ACKNOWLEDGMENTS -->
## Acknowledgments
- **MailSpring Sync**: https://github.com/Foundry376/Mailspring-Sync.git
- **Abseil**: https://github.com/abseil/abseil-cpp.git
- **GXTK7**: https://github.com/GXDE-OS/GXTK7.git
- **GXDE Bernese**: https://github.com/GXDE-OS/gxde-bernese.git
- **BEST README Template**: https://github.com/othneildrew/Best-README-Template.git

<p align="right">(<a href="#readme-top">back to top</a>)</p>



<!-- MARKDOWN LINKS & IMAGES -->
<!-- https://www.markdownguide.org/basic-syntax/#reference-style-links -->
[contributors-shield]: https://img.shields.io/github/contributors/GXDE-OS/gxde-mail.svg?style=for-the-badge
[contributors-url]: https://github.com/GXDE-OS/gxde-mail/graphs/contributors
[forks-shield]: https://img.shields.io/github/forks/GXDE-OS/gxde-mail.svg?style=for-the-badge
[forks-url]: https://github.com/GXDE-OS/gxde-mail/network/members
[stars-shield]: https://img.shields.io/github/stars/GXDE-OS/gxde-mail.svg?style=for-the-badge
[stars-url]: https://github.com/GXDE-OS/gxde-mail/stargazers
[issues-shield]: https://img.shields.io/github/issues/GXDE-OS/gxde-mail.svg?style=for-the-badge
[issues-url]: https://github.com/GXDE-OS/gxde-mail/issues
[license-shield]: https://img.shields.io/github/license/GXDE-OS/gxde-mail.svg?style=for-the-badge
[license-url]: https://github.com/GXDE-OS/gxde-mail/blob/main/COPYING
[product-screenshot]: doc/screenshot.png


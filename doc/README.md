# Open RC Node Documentation

Welcome to the Open RC Node documentation.

This section provides an overview of the project's documentation and serves as the central entry point to the various resources available throughout the repository.

Open RC Node is built around a small set of reusable concepts that can be assembled to create a wide variety of RC systems, from simple vehicles to more advanced multi-node environments.

The goal of this documentation is not to describe every implementation detail, but to help users, makers and developers understand how the different parts of the ecosystem fit together.

---

## Documentation Guide

### New to Open RC Node?

If you are discovering Open RC Node for the first time, this is the recommended starting point.

This section explains how nodes interact within the ecosystem and how Open RC Node differs from traditional RC architectures.

Topics include:

* Node concepts and roles
* Shared machine fleets
* Multi-user environments
* Remote-to-machine interactions
* Network discovery mechanisms
* Typical communication flows

Future documentation will also include diagrams and animations illustrating how remotes, machines and services exchange information across the network.

* [Open RC Node Ecosystem](ecosystem.md)

---

### Building a System

Ready to build your own Open RC Node setup?

This section covers the practical aspects of creating and deploying a system.

#### Quick Start

* [Building an Open RC Node System](building_a_system.md) — Step-by-step guide

#### Hardware

* Available boards
* Supported peripherals
* Motor control
* Servo outputs
* Lighting
* Sound modules
* Extension capabilities

#### Development Environment

* Visual Studio Code
* PlatformIO installation
* Repository setup
* Building and uploading firmware

#### First Project

* Creating a machine
* Creating a remote
* Uploading firmware
* Testing communications
* Debugging tools
* Dashboard overview

---

### Need a Custom Configuration?

One of the key strengths of Open RC Node is its configuration-driven architecture.

Most systems can be created and customized through configuration files without modifying application logic.

Topics include:

* Machine configuration
* Remote configuration
* ComBus configuration
* Module configuration
* Operating modes
* Configuration examples and reference

See [Configuration files](configuration/README.md) — syntax reference for each configuration file format (ComBus channels `.cb`, processing chains `.cbchain`).

---

### Want to Contribute?

If you plan to contribute to Open RC Node or understand its internal architecture, start here.

Topics include:

* [ComBus](combus.md) — the shared register, nodes and the links between them
* [Processing Chains](processing_chains.md) — the behaviour of a machine, subsystem by subsystem
* [Core Architecture](core_architecture.md)
* [Board Architecture](board_architecture.md) - Hardware design and responsabity
* [Modules](../src/core/system/modules/README.md) — the functions of a machine, made of chains that work together: key, failsafe, traction
* Internal services
* Software architecture
* [Development Guidelines](developement/README.md)

See also:

* [Documentation Guidelines](documentation_guidelines.md) — How we structure documentation
* [IA Guidelines](ia-guidelines.md) — Guidelines for AI-assisted development
* [Glossary](glossary.md) — Words used throughout the project

---

### Project Roadmap & Evolution

Track the project's evolution and upcoming features.

* [Roadmap](roadmap.md) — Current development direction
* [Deferred Features](deferred_features.md) — Backlog and future improvements
* [Work in Progress](work_in_progress.md) — Open and coming work sites (start with the master)

Open RC Node is an evolving project. Documentation will continue to grow alongside the architecture and implementation.

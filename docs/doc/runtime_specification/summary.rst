
..
   # *******************************************************************************
   # Copyright (c) 2026 ZF Friedrichshafen AG
   #
   # See the NOTICE file(s) distributed with this work for additional
   # information regarding copyright ownership.
   #
   # This program and the accompanying materials are made available under the
   # terms of the Apache License Version 2.0 which is available at
   # https://www.apache.org/licenses/LICENSE-2.0
   #
   # SPDX-License-Identifier: Apache-2.0
   #
   # Contributors:
   #   Thomas Pfleiderer - Meta model added
   # *******************************************************************************

Summary
=======

What we have so far:

1. Meta Model
-------------

Contains the common language of the framework:

- based on the COVESA VSS specification (``*.vspec`` file)
- extended with attributes, parameters and safety aspects
- described in a meta model specification (``*.yaml`` file)

Conceptually: Meta model = "The rules every function specification must follow"

2. Function Specification
-------------------------

Contains the definition of a single executable element:

- interface
- inputs/outputs
- signals
- parameters
- constraints
- implementation-independent behavior
- metadata

Conceptually: Function specification file = "Single function definition"

   Examples:

   | VehicleSpeed
   | WheelSpeedFusion
   | BatterySOC
   | NavigationRoutePlanner

3. Function API and Code Generators (in progress)
-------------------------------------------------

Contains the interface code derived from the function specification:

- Function API (static API) for C, C++ and Rust
- code generators that create the API (and later the adapter and middleware code)
- some generators depend on the middleware and are not part of the ``autoapiframework`` repository

Conceptually: Function API = "The agreed contract between function and platform"

See :doc:`/doc/function_designer/code_generator_explanation_slides` for details.

4. Runtime Specification (not started)
---------------------------------------

Contains the system composition:

- instantiated functions
- dependencies
- execution sequence
- data flow
- event flow
- deployment hints

Conceptually: Runtime = "How do the functions work together?"

  Examples:

  runtime includes

  functions:

  - VehicleSpeed
  - WheelSpeedFusion

  connections:

  - from: WheelSpeedFusion.Speed
  - to: VehicleSpeed.SpeedInput

  dependencies:

  - VehicleSpeed depends_on WheelSpeedFusion

5. Naming
---------

``*.afs``    Autoapiframework Function Specification files

``*.ars``    Autoapiframework Runtime Specification files


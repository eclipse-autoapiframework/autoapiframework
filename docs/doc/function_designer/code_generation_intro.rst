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
   #   Denisa Ros - documentation
   # *******************************************************************************

Code Generation: Introduction
=============================

**Code generation** turns the function specification (the ``.afs`` file) into source
code. The ``.afs`` file is written once. The code that follows from it is generated, so
it is always consistent with the specification.

The code is created in three parts. Each part has its own role:

1. The **function integrator** creates the function specification file and generates the
   **Function API** (class definition) with Code Generator 1.
2. The **function developer** creates the **Function Adapter** and adds the vehicle
   function.
3. The **middleware integrator** creates the **Middleware Abstraction Module**, which
   connects the adapter to the middleware.

Only Code Generator 1 is part of the Automotive API Framework. The concept works without
Code Generator 2 and 3: the Function Adapter and the Middleware Abstraction Module start
as skeletons that already compile, and the real content is written by hand. Code
Generator 2 and 3 are middleware specific (for example for VAPI). If they are available
for a middleware, they support this manual work.

.. figure:: ../standardization/figures/auto_code_generation_overview.png
   :alt: Code generation workflow in three steps
   :width: 100%

   The workflow of the code generation.

The same three parts, seen as modules of the framework. The red dashed line separates
the middleware independent part (above) from the middleware dependent part (below):

.. figure:: figures/code_generation_modules.svg
   :alt: Autoapiframework modules
   :width: 100%

   Green and red boxes are part of the Autoapiframework.

What comes next
---------------

The following pages describe the code generation in more detail:

- :doc:`tool_selection`: why Pydantic and Jinja2 are used.
- :doc:`python_tooling`: the Python tools for validation and code generation.
- :doc:`afs_validation`: the checks done before code is generated.
- :doc:`code_generator_explanation_slides`: the code creation explained step by step.
- :doc:`code_generator_1`: the Function API generator in detail.

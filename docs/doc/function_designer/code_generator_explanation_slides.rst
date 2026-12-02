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
   #   Thomas Pfleiderer - Code Generation slides (Function API & Code Generation)
   #   Denisa Ros - explanation of the slides
   # *******************************************************************************

Code Generation Explained Slides
================================

This page explains, in plain words, the presentation *Function API & Code
Generation*. It answers one question: **how do we get from one** ``.afs`` **file to
code that can be compiled and run?**

The three parts
---------------

The code generation has three parts. Each part is created by its own code generator.

.. list-table::
   :header-rows: 1
   :widths: 30 50 20

   * - Part
     - What it is
     - Created by
   * - **Function API**
     - The interface contract of the function
     - Code Generator 1
   * - **Function Adapter**
     - The implementation of that interface
     - Code Generator 2
   * - **Middleware Abstraction Layer**
     - The connection to the real middleware
     - Code Generator 3

The Function API generator is described in :doc:`code_generator_1`.

The big picture (slides 2 and 3)
--------------------------------

Think of a vehicle function (for example a hazard light logic written in MATLAB or
C++) that must talk to a vehicle. The function should not care **which middleware**
is used underneath. The Autoapiframework therefore puts three layers between the
function and the middleware.

.. figure:: figures/code_generation_layers.svg
   :alt: Autoapiframework API and code creation
   :width: 100%

   The three generated layers (Function Adapter, Function API, Middleware Abstraction
   Layer) sit between the vehicle function and the middleware. Each layer is created by
   its own code generator. The arrows show that data flows in both directions.

The next figure shows the modules of the framework. The ``.afs`` file is the single
source for all three generators. Code Generator 1 creates the Function API, Code
Generator 2 the Function Adapter and Code Generator 3 the Middleware Abstraction. The
red dashed line separates the middleware independent part (above) from the middleware
dependent part (below).

.. figure:: figures/code_generation_modules.svg
   :alt: Autoapiframework modules
   :width: 100%

   Green and red boxes are part of the Autoapiframework.

.. list-table::
   :header-rows: 1
   :widths: 25 75

   * - Layer
     - Simple explanation
   * - Function API
     - A list of "doors" the function may use: read an input, write an output,
       run ``Init`` / ``Step`` / ``Terminate``, read a parameter constant. It only
       **declares** them. It contains no logic. Like a menu in a restaurant: it says
       what you can order, not how it is cooked.
   * - Function Adapter
     - The code that **fulfils** the Function API. It holds the signal values,
       implements the getters and setters and the lifecycle calls. It is the kitchen.
   * - Middleware Abstraction Layer
     - A thin layer that hides the real middleware. The adapter talks to this layer
       and never to the middleware directly. If the middleware changes, only this
       layer changes. It is the delivery service that brings the data in and out.

**Why three layers?** The vehicle function stays the same, whatever middleware or
platform is used. Only the generated code below the Function API is exchanged.

How the code is created (slides 4 and 5)
----------------------------------------

The code is generated from **Jinja2 templates**. A template is a text file with
placeholders. The generator reads the ``.afs`` file, fills the placeholders and writes
the result (see :doc:`tool_selection` for the reason behind this choice).

Each generator has its own template. The generation runs in two steps.

Step 1: generate a compilable skeleton
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. figure:: figures/code_generation_step1.svg
   :alt: Code creation, step 1
   :width: 100%

   Step 1: every generator renders its Jinja2 template with the data of the ``.afs`` file.

- Code Generator 1 creates the finished Function API.
- Code Generator 2 and 3 create the Function Adapter and the Middleware Abstraction
  Layer, but with **placeholders** where the real logic belongs.
- **All files together can already be compiled.** This is important: the structure is
  correct from the start, and only the missing logic is empty.

Step 2: fill the placeholders
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. figure:: figures/code_generation_step2.svg
   :alt: Code creation, step 2
   :width: 100%

   Step 2: the placeholders are replaced with the final code.

Code Generator 2 and 3 read the ``.afs`` file again and replace the placeholders with the
final code. The result is the complete Function Adapter and the complete Middleware
Abstraction Layer.

In short:

1. **Step 1**: create all files, so the whole structure compiles.
2. **Step 2**: put the real content into the Function Adapter and the Middleware
   Abstraction Layer.

Where the files go (slides 6 and 7)
-----------------------------------

All generated files are written below one ``generated`` folder. The first level is the
programming language. For every function there is one folder named after the function
(``speed_hazard_detection`` in the example), with one sub-folder per layer.

.. code-block:: text

   generated/
   +-- cpp/                                    (the same layout exists for c/ and rust/)
       +-- common/
       |   +-- autoapiframework_enums.h        shared by all functions (Global)
       +-- speed_hazard_detection/
           +-- api/                            Function API
           |   +-- speed_hazard_detection_api.h
           +-- adapter/                        Function Adapter
           |   +-- speed_hazard_detection_fad.h
           |   +-- speed_hazard_detection_fad.cpp
           +-- middleware/                     Middleware Abstraction Layer
               +-- speed_hazard_detection_mw.h
               +-- speed_hazard_detection_mw.cpp

.. list-table::
   :header-rows: 1
   :widths: 25 25 50

   * - Folder
     - Created by
     - Content
   * - ``common/``
     - Code Generator 1
     - Enums that all functions share, for example ``DataQuality`` and
       ``FunctionResult``.
   * - ``<function>/api/``
     - Code Generator 1
     - The Function API: one header file.
   * - ``<function>/adapter/``
     - Code Generator 2
     - The Function Adapter: header and source file.
   * - ``<function>/middleware/``
     - Code Generator 3
     - The Middleware Abstraction Layer: header and source file.

.. note::

   The slides use older names: the folders ``cxx``, ``function_api`` and
   ``function_adapter``, and adapter files without a suffix. The layout above is the
   one agreed by the team and used by Code Generator 1: language folders ``cpp``,
   ``c`` and ``rust``, the sub-folders ``api``, ``adapter`` and ``middleware``, and the
   file suffixes ``_api``, ``_fad`` and ``_mw`` (see :doc:`code_generator_1`). The
   language is chosen with ``--language``.

Demonstrator (slide 8)
----------------------

The last slide shows how the framework is used in a demonstrator with a concrete
middleware, **VAPI**.

.. figure:: figures/code_generation_demonstrator.svg
   :alt: Demonstrator with the VAPI middleware
   :width: 100%

   The demonstrator connects a vehicle function to the VAPI middleware.

- The **vspec catalogue** (the signal catalogue) is used by the ``.afs`` file and by the
  middleware. A separate code generator creates the VSS instances for VAPI from it.
- A **dbc file** (the description of the CAN signals) is the second input for the
  middleware generation.
- The **Middleware Abstraction** is the VAPI-specific part. It connects the Function
  Adapter with VAPI.
- VAPI talks to the **Platform Abstraction** and the **Actuator & Sensor Services**,
  which reach the real hardware.
- The vehicle function itself is not changed for this demonstrator.

Summary
-------

- One ``.afs`` file describes one function. Three generators turn it into three layers.
- **Function API** says *what* can be used.
- **Function Adapter** says *how* it is done.
- **Middleware Abstraction Layer** says *with which middleware*.
- Step 1 creates a skeleton that compiles. Step 2 fills in the content.
- The vehicle function only knows the Function API, so the middleware can be replaced
  without changing the function.

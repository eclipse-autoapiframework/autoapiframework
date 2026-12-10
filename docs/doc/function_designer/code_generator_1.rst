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
   #   Denisa Ros - Code Generator 1 (Function API)
   # *******************************************************************************

Code Generator 1: Function API
==============================

Code Generator 1 creates the **Function API**, the middleware-independent
**interface contract** of one function, from its ``.afs`` file. It is a set of Jinja2
templates driven by ``tools/generate_adapter.py``.

The Function API only **declares** the interface: types, constants and methods. It
contains no implementation. The implementation is split: the Function Adapter
implements ``Init`` / ``Step`` / ``Terminate``, the Middleware Abstraction Layer
implements the getters and setters. The middleware calls ``Init``, ``Step`` and
``Terminate``.

Status of the code generators
-----------------------------

.. list-table::
   :header-rows: 1
   :widths: 22 40 18 20

   * - Generator
     - Output
     - Files
     - Status
   * - Code Generator 1
     - Function API (interface contract)
     - ``<function>_api.*``
     - Implemented
   * - Code Generator 2
     - Function Adapter (``Init`` / ``Step`` / ``Terminate``)
     - ``<function>_fad.*``
     - Middleware specific, not part of the framework
   * - Code Generator 3
     - Middleware Abstraction Layer (getters and setters)
     - ``<function>_mw.*``
     - Middleware specific, not part of the framework

Code Generator 2 and 3 are middleware specific (for example for VAPI) and are not part
of the Automotive API Framework. The concept works without them: the Function Adapter
and the Middleware Abstraction Layer are written by hand, and Code Generator 2 and 3
support this work where a middleware provides them (see
:doc:`code_generator_explanation_slides`). For C++, Code Generator 1 can also create
the skeletons of the Function Adapter and the Middleware Abstraction Layer (step 1,
option ``--parts``): every function they must contain, with placeholders for the content.
The content itself (step 2) is written by hand or by Code Generators 2 and 3.

Usage
-----

.. code-block:: powershell

   AutoAPIFunctionDesigner_CodeGen_1 speed_hazard_detection.afs
   AutoAPIFunctionDesigner_CodeGen_1 speed_hazard_detection.afs --language rust --output-dir out
   AutoAPIFunctionDesigner_CodeGen_1 f.afs --output-dir out --enums-dir shared/include
   AutoAPIFunctionDesigner_CodeGen_1 f.afs --parts api,adapter,middleware

   # without the executable
   python generate_adapter.py ..\examples\speed_hazard_detection.afs --language cpp

.. list-table:: Options
   :header-rows: 1
   :widths: 25 75

   * - Option
     - Meaning
   * - ``--language cpp|c|rust``
     - Target language. Default: ``cpp``.
   * - ``--output-dir <dir>``
     - Root of the generated tree. Default: the ``generated`` folder of the
       ``function_designer`` project; the current directory if the project is not found.
   * - ``--enums-dir <dir>``
     - Folder for the shared enums file. Default: ``<output-dir>/<language>/common``.
       Use one folder per language: the C and C++ enums files have the same name.
   * - ``--parts <list>``
     - Comma-separated parts to generate: ``api`` (Function API), ``adapter`` (Function
       Adapter skeleton), ``middleware`` (Middleware Abstraction Layer skeleton).
       ``adapter`` and ``middleware`` are available for ``cpp`` only. Default: ``api``.
   * - ``--skip-validation``
     - Do not run the full validation before generating.
   * - ``--help``, ``--version``
     - Show help or version.

In the GUI, the same generator runs with **Create API**. For C++ it generates all three
parts (``--parts api,adapter,middleware``), for C and Rust the Function API. The output
folder is set in *Settings* (*Generated code folder*). The shared enums always go to
``<folder>/<language>/common``. The code is generated from the ``.afs`` file on disk:
if the specification has unsaved changes, *Create API* asks you to save it first
(*Save and Create API* or *Cancel*). Nothing is generated from an unsaved specification.

Exit codes: ``0`` code generated, ``1`` validation or generation failed, ``2`` usage
error.

Processing steps
----------------

1. The ``.afs`` file is fully validated (see :doc:`afs_validation`). If it is invalid,
   generation is aborted and nothing is written.
2. Every parameter must have a ``defaultValue``. A null value is accepted by the
   validation, but a constant cannot be generated without a value, so generation stops
   with an error that names the parameters.
3. The shared enums file is created if it is missing, and regenerated only when the
   meta model version in the ``.afs`` file differs from the one in the existing file.
4. The Function API template of the selected language is rendered and written.
5. With ``--parts``, the Function Adapter and the Middleware Abstraction Layer skeletons
   are rendered and written (C++ only).

Generated folder layout
-----------------------

.. code-block:: text

   generated/
   +-- cpp/
   |   +-- common/
   |   |   +-- autoapiframework_enums.h            <- Code Generator 1 (shared by all functions)
   |   +-- speed_hazard_detection/
   |       +-- api/
   |       |   +-- speed_hazard_detection_api.h    <- Code Generator 1
   |       +-- adapter/
   |       |   +-- speed_hazard_detection_fad.h    <- skeleton (--parts adapter)
   |       |   +-- speed_hazard_detection_fad.cpp  <- skeleton (--parts adapter)
   |       +-- middleware/
   |           +-- speed_hazard_detection_mw.cpp   <- skeleton (--parts middleware)
   +-- c/      common/autoapiframework_enums.h,  speed_hazard_detection/api/speed_hazard_detection_api.h
   +-- rust/   common/autoapiframework_enums.rs, speed_hazard_detection/api/speed_hazard_detection_api.rs

- One ``.afs`` file describes one function and gets one folder, named after the
  function in snake_case (``SpeedHazardDetection`` -> ``speed_hazard_detection``).
- Several functions generated into the same output folder share one ``common/``.
- The ``adapter/`` and ``middleware/`` folders are created only with ``--parts``
  (C++ only). They contain skeletons: the structure is complete and compiles, the
  content is marked with ``TODO`` comments. Their content is not part of the framework:
  it is written by hand, or by Code Generators 2 and 3, which can start from these
  skeletons or generate their own code that fits the Function API.
- The api file includes the enums file with a relative path
  (``../../common/autoapiframework_enums.h``), so no extra include directory is needed.

.. list-table:: File suffixes
   :header-rows: 1
   :widths: 15 85

   * - Suffix
     - Layer
   * - ``_api``
     - Function API (interface contract) - Code Generator 1
   * - ``_fad``
     - Function Adapter (``Init`` / ``Step`` / ``Terminate``) - skeleton by Code
       Generator 1, content by hand or Code Generator 2
   * - ``_mw``
     - Middleware Abstraction Layer (getters and setters) - skeleton by Code
       Generator 1, content by hand or Code Generator 3

Shared enums
------------

The shared enums file contains only the enums of the meta model whose values exist at
**runtime**, that is, values that the generated code returns, stores or passes on:

.. list-table:: Enums in the shared file
   :header-rows: 1
   :widths: 20 80

   * - Enum
     - Used in the generated code as
   * - ``FunctionResult``
     - Return type of ``Init`` / ``Step`` / ``Terminate``.
   * - ``DataQuality``
     - Quality of a signal (``quality`` field of the value + quality struct).
   * - ``ErrorSeverity``
     - Type of the ``k<Error>_Severity`` constants of the error interfaces.

The other enums of the meta model (``ASIL``, ``Direction``, ``RunType``,
``SupervisionType``) are **design-time** information. Their values are fixed in the
``.afs`` file, and Code Generator 1 uses them to decide which code it writes, so no
enum type is needed in the code:

.. list-table:: Design-time enums
   :header-rows: 1
   :widths: 20 80

   * - Enum
     - Becomes in the generated code
   * - ``Direction``
     - A getter (``input``) or a setter (``output``).
   * - ``RunType``
     - ``Init`` / ``Step`` / ``Terminate``, and ``kStepCycleTimeMs`` for a cyclic runnable.
   * - ``SupervisionType``
     - ``kStepMaxExecutionTimeMs`` for deadline supervision.
   * - ``ASIL``
     - A comment at the runnable.

If one of them is needed at runtime later (for example by the middleware), it can be
added to the enums template.

Mapping from ``.afs`` to the Function API
-----------------------------------------

.. list-table::
   :header-rows: 1
   :widths: 22 28 25 25

   * - ``.afs``
     - C++
     - C
     - Rust
   * - ``name``
     - ``class SpeedHazardDetection``
     - prefix ``SpeedHazardDetection_``
     - ``trait SpeedHazardDetectionApi``
   * - Data interface, ``direction: input``
     - ``float Get_Vehicle_Speed() const``
     - ``float SpeedHazardDetection_Get_Vehicle_Speed(const ..._Context* ctx)``
     - ``fn get_vehicle_speed(&self) -> f32``
   * - Data interface, ``direction: output``
     - ``void Set_Vehicle_Body_Lights_Hazard_Request(bool value)``
     - ``void ..._Set_...(..._Context* ctx, bool value)``
     - ``fn set_...(&mut self, value: bool)``
   * - ``runtimeCompanion.qualityCode``
     - The getter returns, and the setter takes, a struct with ``value`` and
       ``quality`` (``Vehicle_Speed_Data Get_Vehicle_Speed() const``), so value and
       quality are always read or written together, in one call
     - ``..._Get_..._Qualifier(ctx)`` / ``..._Set_..._Qualifier(ctx, value)``
     - ``get_..._qualifier`` / ``set_..._qualifier``
   * - Parameter
     - ``static constexpr float kVehicle_Chassis_SpeedHazardForward = 10.0F;``
     - ``#define AUTOAPIFRAMEWORK_SPEEDHAZARDDETECTION_K...``
     - ``pub const K_VEHICLE_CHASSIS_SPEEDHAZARDFORWARD: f32``
   * - Scheduling entry
     - ``FunctionResult Init();`` / ``Step();`` / ``Terminate();``
     - ``FunctionResult SpeedHazardDetection_Step(..._Context* ctx)``
     - ``fn step(&mut self) -> FunctionResult``
   * - ``cycleTimeMs`` (cyclic)
     - ``static constexpr std::uint32_t kStepCycleTimeMs``
     - ``#define ..._STEP_CYCLE_TIME_MS``
     - ``pub const STEP_CYCLE_TIME_MS: u32``
   * - ``supervision.deadline.maxExecutionTimeMs``
     - ``kStepMaxExecutionTimeMs``
     - ``..._STEP_MAX_EXECUTION_TIME_MS``
     - ``STEP_MAX_EXECUTION_TIME_MS``

Further details:

- Only the runnables present in the ``.afs`` file are declared. Init, Step and
  Terminate are optional.
- Every lifecycle method returns ``FunctionResult`` (``success``, ``failure``,
  ``notAvailable``).
- ``unit``, ``min``, ``max`` and ``implementedASIL`` appear as comments next to the
  declarations.
- VSS names are turned into identifiers by replacing ``.`` with ``_``
  (``Vehicle.Speed`` -> ``Vehicle_Speed``); Rust uses lower case.

Data type mapping
~~~~~~~~~~~~~~~~~

.. list-table::
   :header-rows: 1
   :widths: 25 25 25 25

   * - ``dataType``
     - C++
     - C
     - Rust
   * - ``float`` / ``double``
     - ``float`` / ``double``
     - ``float`` / ``double``
     - ``f32`` / ``f64``
   * - ``int8`` ... ``int64``
     - ``std::int8_t`` ... ``std::int64_t``
     - ``int8_t`` ... ``int64_t``
     - ``i8`` ... ``i64``
   * - ``uint8`` ... ``uint64``
     - ``std::uint8_t`` ... ``std::uint64_t``
     - ``uint8_t`` ... ``uint64_t``
     - ``u8`` ... ``u64``
   * - ``boolean`` / ``bool``
     - ``bool``
     - ``bool``
     - ``bool``
   * - ``string``
     - ``const char*``
     - ``const char*``
     - ``&'static str``

Example (C++)
-------------

Extract of ``speed_hazard_detection_api.h`` generated from
``speed_hazard_detection.afs``:

.. code-block:: cpp

   #include "../../common/autoapiframework_enums.h"

   namespace autoapiframework {

   class SpeedHazardDetection
   {
   public:
       // Signal data: value and quality in one struct, read or written in one call
       struct Vehicle_Speed_Data
       {
           float value{0.0F};   // km/h [0.0 .. 300.0]
           DataQuality quality{DataQuality::uninitialized};
       };
       ...
       // Parameters (tunable: false)
       static constexpr float         kVehicle_Chassis_SpeedHazardForward      = 10.0F;   // percent [0.0 .. 100.0]
       static constexpr std::uint32_t kVehicle_Chassis_HazardRequestDurationMs = 3000U;   // ms [0 .. 600000]

       // Scheduling
       static constexpr std::uint32_t kStepCycleTimeMs = 20U;

       FunctionResult Init();       // runType: init,      ASIL B
       FunctionResult Step();       // runType: cyclic,    ASIL B, cycle 20 ms
       FunctionResult Terminate();  // runType: terminate, ASIL QM

       // Inputs
       Vehicle_Speed_Data Get_Vehicle_Speed() const;    // km/h [0.0 .. 300.0]
       ...
       // Outputs
       void Set_Vehicle_Body_Lights_Hazard_Request(Vehicle_Body_Lights_Hazard_Request_Data value);
       ...
   };

   } // namespace autoapiframework

In C, the API is a set of functions on an opaque ``SpeedHazardDetection_Context``
handle; in Rust, it is the trait ``SpeedHazardDetectionApi``. The C context structure,
the Rust struct implementing the trait and the method bodies belong to the
implementation: ``Init`` / ``Step`` / ``Terminate`` to the Function Adapter, the getters
and setters to the Middleware Abstraction Layer.

Limitations
-----------

- Error interfaces (``errorInterfaces``, candidate interface type) are not yet read
  from the ``.afs`` file, so no code is generated for them. The templates already
  contain the parts for error interfaces.
- The cycle time constant has a fixed name (``kStepCycleTimeMs``). A function with
  more than one cyclic runnable would generate duplicate constants.
- Array signals (for example ``float[]``) are not supported yet: the generated C++
  code does not compile for them.
- The value + quality struct is generated for C++ only. In C and Rust, value and
  quality are still read and written with two separate calls.

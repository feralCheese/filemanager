## MODIFIED Requirements

### Requirement: Runtime enhancement by system capability
The program SHALL detect at runtime the Kickstart version and available chip and fast memory. It SHALL function correctly on a WB1.3 stock A500 with 512K chip. It SHALL enable larger caches, richer presentation and Workbench integration only when newer systems and more memory are detected. Baseline behaviour MUST NOT depend on 2.x/3.x-only APIs.

Workbench integration by system:
- **2.0 and later**: dropping Workbench icons onto the window (AppWindow), and starting NewShell for CLI Here.
- **3.0 and later**: the system busy pointer.
- **3.5 and later (workbench.library V44)**: dropping onto Workbench drawer windows, and opening files through Workbench.

#### Scenario: Runs on stock A500
- **WHEN** the program runs under Kickstart 1.3 with 512K chip and no fast RAM
- **THEN** all core browsing and operations work with reduced caches

#### Scenario: Enhanced on a newer system
- **WHEN** the program runs on an Amiga with Kickstart 3.x and additional RAM
- **THEN** larger directory caches and enhanced icon display are used automatically

#### Scenario: Workbench features absent on 1.3
- **WHEN** the program runs under Kickstart 1.3
- **THEN** it runs without the Workbench drop features and without showing any error about them

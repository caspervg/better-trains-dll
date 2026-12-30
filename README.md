# Better Trains DLL

*Custom train configurations for SimCity 4.*

## Features

- Multiple different train styles can coexist without mixing randomly.
- The length of trains can be configured individually.
- Supports custom rear carriages, such as a reversed engine at the end of a train.
- Supports complex train consists with train cars appearing in a specific order.

**NOTE:** These features only have an effect with train automata mods that have been updated to be compatible with the DLL
(e.g. [VDK Vol04](https://www.sc4evermore.com/index.php/downloads/download/302-bsc-vdk-train-mods-vol-04-glr-tram-mod-vol04) and [Vol06](https://www.sc4evermore.com/index.php/downloads/download/307-bsc-vdk-train-mods-vol-06-super-express-trains)).

The DLL is optional, so automata plugins can be designed to function with and without the DLL.

Additional features:

- Fixes the long-train-car glitch of cars pointing sideways when cars were longer than 22.5 meters. Train cars can now be up to 33.5 meters long.

## System requirements

- SimCity 4, version 1.1.641 (the digital release)
  ([more info](https://community.simtropolis.com/forums/topic/762980-the-future-of-sc4-modding-the-matter-of-digital-vs-disc-and-windows-vs-macos-in-the-dll-era/))
- Windows 10+ or Linux

## Installation

- Copy the DLL into the top-level directory of either Plugins folder
  (place it directly in `<Documents>\SimCity 4\Plugins` or `<SC4 install folder>\Plugins`, not in a subfolder).
- Copy the .dat file anywhere into your Plugins folder.

Alternatively, install the mod using sc4pac: [memo:better-trains-dll](https://memo33.github.io/sc4pac/channel/?pkg=memo:better-trains-dll)

## Troubleshooting

The plugin writes a `.log` file in `<Documents>\SimCity 4\Logs`.
The log contains status information for the most recent run of the plugin.

If no `.log` file is written, the DLL failed to load.
In this case, make sure the [Microsoft Visual C++ 2022+ x86 Redistributable](https://aka.ms/vs/17/release/vc_redist.x86.exe) is installed.

------------------------------------------------------------

## Occupant Groups

Each train type uses one engine Occupant Group and one ordinary train-car Occupant Group. Rear carriages use a separate Occupant Group.

| Train type | Engine | Train car | Rear carriage |
|---|---:|---:|---:|
| Commute train | `0x4215` | `0x4201` | `0x7EFCE0EF` |
| Freight train | `0x4216` | `0x4203` | `0x0000421A` |
| El-train | `0x422C` | `0x422D` | `0x9E6621F9` |
| Monorail | `0x422E` | `0x422F` | `0xD82D34A1` |
| Subway | `0x4217` | `0x4208` | `0x68415AB9` |

If no rear carriage exists, the ordinary train-car Occupant Group is used.

## Train configuration properties

Add these properties to a train engine Exemplar (see [new_properties.xml](https://github.com/NAMTeam/New_Properties.xml/issues/23)).
All of them are optional.

| Property | ID | Type | Description |
|---|:---:|:---:|---|
| Preferred Train Cars | `0xEC365920` | Uint32 array | One or more S3D model TGIs for the cars used after the engine |
| Train Car Sequence Order | `0xEC365921` | Uint8 | Selects how preferred train cars are ordered |
| Preferred Rear Carriage | `0xEC365922` | Uint32 array | S3D model TGI for the final car |
| Valid Train Lengths | `0xEC365923` | Uint32 | 32-bit mask describing which train lengths are allowed |

The array properties use this format: `[Type, Group, Instance 1, Instance 2, …]`

> [!Warning]
> Each train automaton should use a unique Model Resource Key, so no two train automaton Exemplars should share the same primary S3D model.
> The game spawns train cars by the Model Resource Key (the S3D model TGI); if it does not uniquely correspond to a single Exemplar, this can cause issues.
>
> The DLL now rejects train configurations with this problem and prints a warning to the .log file instead.

### Sequence order values

| Value | Name | Behavior |
|:---:|---|---|
| `0` | Repeat | Repeats the preferred cars in their listed order |
| `1` | Random | Chooses each car randomly from the list |
| `2` | Repeat Last | Uses the preferred cars in their listed order, then repeats only the last car |
| `3` | Random From Second | Uses the first listed car as the first car (e.g. pantograph or coal tender), then chooses the remaining cars randomly |

### Valid Train Lengths mask

Property `0xEC365923` is a 32-bit mask. Bit `n` allows a train length of `n+1`. Bit 31 represents lengths greater than or equal to 32.

- Bit 0: engine only
- Bit 1: first car
- Bit 2: second car
- Bit 31: 31 or more cars

The total length includes the engine. For example, a mask of:

- `0x00000001`: Exactly 1 car (engine only)
- `0x00000002`: Exactly 2 cars (engine + car)
- `0x00000003`: 1 or 2 cars
- `0x00000004`: Exactly 3 cars
- `0x00000020`: Exactly 6 cars
- `0x0000003C`: 3-6 cars
- `0x0000007C`: 3-7 cars

The Automata Controller dynamically populates all trains based on congestion (e.g. to length 3 to 8).
If such a train has a non-allowed length according to the mask, the length of the train is reduced (or increased) until the length is valid.

## Railway signals

The DLL can control railway signals on lots. A signal is red when a train is in the section up to the next signal, yellow when the next signal is red, and green otherwise.
This works for all trains, including the Maxis trains. All branches of a switch belong to the section.

A signal is an effect prop (it has the property `Prop effect` `0xC98204B8`) with these properties:

| Property | ID | Type | Description |
|---|:---:|:---:|---|
| Railway Signal | `0x4E4E1DF0` | Uint32 | Sum of the flags in the next table |
| Effects of the states | `0xC98204B8` to `0xC98204BF` | String | Effect names of states 0 to 7. All 8 are necessary |

| Flag | Meaning |
|:---:|---|
| `0x00` | The signal stands on the right of its track, seen by the driver |
| `0x01` | The signal stands on the left of its track |
| `0x02` | The signal hangs above its track |
| `0x04` | Counterflow signal: it opens only if the trains use the track next to it in both directions |
| `0x08` | Sign, for example a speed digit: it shows the aspect of the signal at the same place |
| `0x10` | Second signal on the same mast, and the signs of that signal |

| State | Aspect |
|:---:|---|
| `0`, `1` | Day and night without the DLL |
| `2`, `3` | Red, day and night |
| `4`, `5` | Yellow, day and night |
| `6`, `7` | Green, day and night |

Place the prop at most 13 m from the middle of its track. The .log file lists the signals that found no track.

## TGI considerations

To facilitate installing multiple train styles side-by-side, train automata must not use the same TGIs as the Maxis trains. Instead of replacing the Maxis trains directly, use unique new TGIs and include a blocker for the original Maxis TGI. A blocker is an Automaton Exemplar with most properties removed; for example only keep:

- Parent Cohort: 0-0-0
- Exemplar Type: "Vehicles"
- Exemplar Name: append "Blocker" for clarity

> [!Note]
> The same blocker can be included with every train style. If only one train is installed, this has the same effect as replacing the Maxis automata directly, even if the DLL is not installed. This makes the DLL completely optional, allowing you to release the same train automata file for people that have the DLL and (with a subset of features) for those without it. Hence, there is no need to create two different variants of the files.

To avoid ID conflicts, note that automata models and textures can use custom Group IDs, just like BATs. The TGIs of a typical automaton could look like this:

| TGI | Role |
|---|---|
| `T:0x6534284A G:0x096E6739 I:<X>` | Automaton Exemplar |
| `T:0x2026960B G:0x0A554AE0 I:<X>` | User Visible Name Key LText |
| `T:0x856DDBAC G:0x6A386D26 I:<X>` | PNG button icon (properties 0x8A2602B8 and 0xABE1AF70) |
| `T:0x5AD0E817 G:<Y> I:<Z>` | S3D model |
| `T:0x7AB50E44 G:<Y> I:<Z'>` | FSH texture |

where `X` and `Y` are random, and `Z` and `Z'` can be non-random.

> [!Important]
> The FSH instance `Z'` must be unused by the Maxis-default FSH Group ID `G:0x1ABE787D`, so an FSH file `T:0x7AB50E44 G:0x1ABE787D I:<Z'>` must not exist, since the Maxis GID would have priority over `Y`. Conversely, this means your S3D model may use some materials from the Maxis files (e.g. for the wheels) which use the Maxis GID instead of `Y`.

> [!Tip]
> If you create multiple train styles, it is convenient to use a fixed instance `Z`/`Z'` for all of them, but just change the Group ID `Y` for each train style (as well as the Exemplar IID `X`, of course).

Following these tips will ensure that TGI conflicts do not arise.

------------------------------------------------------------

## Information for developers

### Building the plugin

The DLL is compiled using `clang` as a cross-compiler.
Check the [Makefile](Makefile) for details.
```sh
git submodule update --init
make
```
The source code is mostly compatible with MSVC, although platform-specific tweaks may be required.

### License

This project is licensed under the GNU Lesser General Public License version 3.0.
See [LICENSE.txt](LICENSE.txt) for more information.

### 3rd party code

- [gzcom-dll](https://github.com/nsgomez/gzcom-dll/tree/master) LGPL 2.1
- [sc4-dll-utilities](https://github.com/0xC0000054/sc4-dll-utilities) LGPL 2.1
- [Windows Implementation Library](https://github.com/microsoft/wil) MIT License

# How to make your own railway signals

This guide explains how to make a signal set for another country. You need no change of the DLL and no C++.

## How the parts work together

| Part | What it does | Format |
|---|---|---|
| Dark signal | The mast and the panel, with all lamps off | Normal prop with a model |
| Lamps | One effect for each picture that the signal can show | EffDir, compiled from an `.fx` file |
| Lamp prop | A prop without a model. It names the effects and has the properties for the DLL | Exemplar |
| Rule | Optional. Selects the picture | Lua |
| Place | Puts the dark signal and the lamp prop beside the track | Lot, or T21 exemplar of a network tile |

The DLL finds the track beside each lamp prop, follows it to the next signal and looks for trains. Then it sets the state of the prop. The state selects the effect.

A signal has 3 to 7 pictures, and it can be off. The names red, yellow and green are only other names for the pictures 1, 2 and 3. The effects decide which lamps the player sees.

Without the DLL, the game shows only states 0 and 1.

## Step 1: Plan the pictures

Write a table of all pictures of your signal, and what each one tells the driver.

- One prop has at most 7 pictures. A signal shows pictures 4 to 7 only if its rule returns them. A sign without a rule shows the same picture as its signal, so it needs the effects of these pictures too.
- Use pictures 1 to 3 so that they also make sense without a rule: 1 (red) for a train in the section, 2 (yellow) for a train in the section after it, 3 (green) for free track. If a rule fails, the signal shows these.
- For parts that change separately, for example a speed digit, use a second prop at the same place, as a sign (flag `0x08`). Each prop can have its own rule.

British signal with 4 aspects:

| Free sections | Lamps | Picture |
|:---:|---|---|
| 0 | red | 1 or `"red"` |
| 1 | one yellow | 2 or `"yellow"` |
| 2 | two yellow | 4 |
| 3 or more | green | 3 or `"green"` |

## Step 2: Make the dark signal

Make a normal prop with all lamps off. The lamps come from the effect, so new aspects need no new render.

- At orientation 0, the driver looks and drives towards +x. The front of the panel looks towards -x. Signals on the right of the track are then on the +z side.
- The game turns a prop only in steps of 90 degrees. For diagonal track, make a second set, see [Diagonal track](#diagonal-track).
- Make the signal larger than in reality. Ours are 1.33 times larger. At zoom 5, one metre is only about 14 pixels.
- Make the panel around the lamps dark. The lamps then have contrast by day.
- Do not put the model and the effect in one prop. In our test, the game showed the lamps but mostly not the model.

## Step 3: Make the lamps

### Models of the lamps

Each lamp is a small S3D model that adds light to the picture. Do not use the effect command `texture`: such a picture always turns to the camera, and floats beside the signal in the side view.

What works well for us:

- Two plates in one model, one for each of the two views that show the front of the signal. Seen from above, each plate faces its camera. Plate 1 is turned 22.5 degrees from the front of the panel, to the right of the driver. Plate 2 is turned 67.5 degrees, to the left of the driver. In the axes of step 2, their fronts look to (x, z) = (-0.92, 0.38) and (-0.38, -0.92).
- The plates stand at least 0.35 m in front of the panel, on the line of sight to the lens. If they are nearer, the panel hides a part of them.
- At zoom 5, the cameras look down at 45 degrees. Draw the texture as the camera sees the lamp.
- The plates lean a little to the ground. A plate that stands upright also shows as a thin light strip from behind.
- The lens and its glow are one picture. Two pictures at the same place do not add up to a steady light.
- The model (type `0x5AD0E817`) and its textures (FSH, type `0x7AB50E44`) have the group `0xBADB57F1`. The material has the source blend "source alpha" and the destination blend "one".
- The RGB channels of the texture have the colour of the light, and the alpha channel has its brightness. Alpha 0 gives no light. Use a format with a full alpha channel, for example 32 bits.

| Size of our lamps | Day | Night |
|---|---|---|
| Side of the plate | 1.12 m | 2.24 m |
| Texture | 32 x 32 pixels | 64 x 64 pixels |
| Radius of the lens | 0.17 m | 0.17 m |
| Radius of the glow | 0.55 m | 1.1 m |

For zoom 4 and zoom 3, we use a second model with a larger lens and glow. A small lamp is not visible there.

### The effects

Compile the `.fx` file with `effdir-compile`. It is in the branch [`feat/fx-compiler`](https://github.com/caspervg/sc4-effects-extensions/tree/feat/fx-compiler/tools/effdir-editor) of sc4-effects-extensions and needs [uv](https://docs.astral.sh/uv/). Run it in the folder `tools/effdir-editor`:

```
uv run effdir-compile signals.fx -o MySignals.dat --instance 0x12345678
```

The instance ID must be your own. The effect names must also be your own, so start them with your name or your country.

```
# The instance IDs of your lamp models
modelID uk_lamp_red    0x12345600
modelID uk_lamp_yellow 0x12345601
modelID uk_lamp_green  0x12345602

# A steady lamp: one particle at a time. The next one starts when the last one ends
define ukLamp "colour"
    particles uk_%{colour}_light
        life 0.4 -preroll 0.2
        emit -inject 1 -loop 0.4 0
        source -point
        color "1 1 1"
        alpha 1
        size 1
        model uk_lamp_%{colour} -light -applyAlpha
    end
enddef
create ukLamp "red"
create ukLamp "yellow"
create ukLamp "green"

# One effect for each picture. x y z = place of the lens in metres, from the foot of the signal
define ukPicture "name colour x y z"
    effect uk_%{name} -noAutoStop -priority 3
        particleEffect uk_%{colour}_light -offset "%x %y %z" -lodRange 3 5
    end
enddef
create ukPicture "main_red red -0.106 4.808 0"
create ukPicture "main_yellow yellow -0.106 4.507 0"
create ukPicture "main_green green -0.106 5.103 0"
create ukPicture "upper_yellow yellow -0.095 5.103 -0.549"

# Two yellow lamps
effect uk_main_two_yellow -noAutoStop -priority 3
    visualEffect uk_main_yellow
    visualEffect uk_upper_yellow
end
```

- **Place:** x is negative, because the front looks towards -x. y is the height. z is positive to the right of the driver.
- **Pause:** `-preroll` lights the lamp also when the game is paused.
- **Lamps beside each other:** give them different x values, 2 cm less for each metre to the right (z). The game draws them in the order of their place, and a lamp can hide the one that comes after it. With the same x, our lamps flickered.
- **Zooms:** `-lodRange 3 5` shows the lamp at zooms 3 to 5. For different models, use one line for each zoom. Without a line for zoom 3, the lamp is dark there:

```
particleEffect uk_red_light -offset "%x %y %z" -lod 5
particleEffect uk_red_far_light -offset "%x %y %z" -lod 4
particleEffect uk_red_far_light -offset "%x %y %z" -lod 3 -sizeScale 1.7
```

- **Lamps that flash:** use `life 0.66 -preroll 0.3`, `emit -inject 1 -loop 1 0` and `alpha 0 1 1 1 1 1 1 0`. This gives one flash each second.
- **Pictures with more than one lamp:** make an effect with one `visualEffect` line for each lamp:

```
effect de_slow -noAutoStop -priority 3
    visualEffect uk_main_green
    visualEffect uk_main_yellow
end
```

### Diagonal track

The game turns a prop only in steps of 90 degrees. So signals on diagonal track need a second dark model, second lamp models, second effects with their own names, and second lamp props.

- Turn the dark model 45 degrees clockwise, seen from above.
- Calculate the new place of each lens: new x = 0.7071 * (x - z), new z = 0.7071 * (x + z). The height stays the same.
- Do not turn the lamp plates with the signal, because the cameras do not turn. Make new plates that face the same two cameras and stand in front of the turned panel.

## Step 4: Make the lamp prop

Make an exemplar with type `0x6534284A`, group `0xC977C536` and your own instance ID. Our props have these properties:

| Property | Type | Value |
|---|---|---|
| `0x00000010` Exemplar Type | Uint32 | `0x0000001E` |
| `0x00000020` Exemplar Name | String | your name |
| `0x27812810` Occupant Size | Float32 | 3, 9, 3 (width, height, depth) |
| `0x49C9C93C` Nighttime State Change | Uint8 | 1 |
| `0x6A5E0727` Active Lot State | Uint8 | 3 |
| `0x6A959E71` Requires Power to Appear | Bool | true |
| `0xA977A86B` Prop occupant class ID | Uint32 | `0x2977AA49` |
| `0xE9822D62` BuildingNoModelProperty | Uint32 | 0 |
| `0xC98204B8` to `0xC98204BF` | String | the first 8 effect names, see below |
| `0xC98204C0` to `0xC98204C7` | String | optional, the effect names of pictures 4 to 7 |
| `0x4E4E1DF0` Railway Signal | Uint32 | the flags, see below |
| `0x4E4E1DF1` Railway Signal Rule | String | optional, the name of the Lua function |
| `0x4E4E1DF2` Railway Signal Value | Uint32 | optional, a number for the Lua functions |

With `0x6A959E71` = true, a prop on a lot shows only if the lot has power.

### The states

The state selects the effect: state n has the property `0xC98204B8` + n. Each picture has two states, one for day and one for night.

| Properties | States | Picture | British signal |
|---|:---:|---|---|
| `0xC98204B8`, `0xC98204B9` | 0, 1 | without the DLL | `off` |
| `0xC98204BA`, `0xC98204BB` | 2, 3 | 1 or `"red"` | `uk_main_red` |
| `0xC98204BC`, `0xC98204BD` | 4, 5 | 2 or `"yellow"` | `uk_main_yellow` |
| `0xC98204BE`, `0xC98204BF` | 6, 7 | 3 or `"green"` | `uk_main_green` |
| `0xC98204C0`, `0xC98204C1` | 8, 9 | 4 | `uk_main_two_yellow` |
| `0xC98204C2`, `0xC98204C3` | 10, 11 | 5 | - |
| `0xC98204C4`, `0xC98204C5` | 12, 13 | 6 | - |
| `0xC98204C6`, `0xC98204C7` | 14, 15 | 7 | - |

- The first 8 properties are necessary. If one is missing, the DLL ignores the prop and writes nothing in the log.
- Leave no gap. The game stops counting at the first property that is missing, so all pictures after it do not work.
- The effect name `off` shows nothing. The game knows this word.
- Use different effects for day and night if you want a larger glow at night.
- If the signal must also show something without the DLL, put the red effect in states 0 and 1.

### The flags

Add the values that you need.

| Flag | Meaning |
|:---:|---|
| `0x00` | The signal stands on the right of its track, seen by the driver |
| `0x01` | The signal stands on the left of its track |
| `0x02` | The signal hangs above its track |
| `0x04` | Counterflow signal: it opens only if the trains use the track next to it in both directions |
| `0x08` | Sign: it belongs to the signal at the same place |
| `0x10` | Second signal on the same mast, and the signs of that signal |
| `0x20` | Distant signal: it starts no section |

- The flag must agree with the place of the signal. It does not change the track that the trains use. A British signal usually stands on the left: use `0x01` and place it on the left of its track.
- A counterflow signal beside normal double track is always red, because the trains use each track in one direction only.
- A sign has no track of its own. It must have the same place (at most 1 m away) and the same orientation as its signal. The place flags of a sign do nothing.

## Step 5: Write the rule

You need a rule only if the standard aspects are not enough. Without a rule:

| Signal | Red | Yellow | Green |
|---|---|---|---|
| Main signal | a train is in its section | a train is in the section of the next signal | otherwise |
| Distant signal | never | a train is in the section of the next signal | otherwise |
| Sign | as its signal | as its signal | as its signal |

Put the functions in a Lua file with type `0xCA63E2A3`, group `0x4A5E8EF6` and your own instance ID:

```lua
--#-package:12345678#
rail_signals = rail_signals or {}

-- British signal with 4 aspects. Picture 4 = two yellow lamps
rail_signals.uk_4_aspects = function(s)
   if s.free == 0 then return "red" end
   if s.free == 1 then return "yellow" end
   if s.free == 2 then return 4 end
   return "green"
end
```

- The first line must be the first line of the file. Its number must be your own. If two files have the same number, the game loads only one of them.
- Keep the second line as it is. Without `or {}`, your file deletes the rules of other mods.
- The names of the rules are shared by all mods. Start them with your country or your name.
- In the property, write only the name: `uk_4_aspects`, not `rail_signals.uk_4_aspects`.

### What the function gets

| Field | Type | Meaning |
|---|---|---|
| `s.free` | number, 0 to 4 | Free sections after the signal. 0 = a train is in the section of this signal, or the signal found no track. 4 = 4 or more, or no other main signal follows in about 1 km (64 tiles). For a distant signal: the number of the next main signal |
| `s.value` | number | Railway Signal Value of this prop. A sign without a value gets the value of its signal. 0 = no value |
| `s.next_value` | number | Railway Signal Value of the next main signal. 0 = no value, or no main signal follows in about 1 km |
| `s.approach` | boolean | `true` if a train comes to this signal, at most about 1 km away, and no other main signal is between them |

### What the function returns

| Value | What the signal shows |
|---|---|
| `1` to `7` | The picture with this number. The prop must have the effects of this picture |
| `"red"`, `"yellow"`, `"green"` | Pictures 1, 2 and 3 |
| `"off"` | No lamps. It needs no effect |

Anything else is an error. A sign without a rule shows the picture with the same number as its signal. If the sign does not have this picture, it shows nothing.

### What the DLL does

- It calls the function only when one of the fields changes. So do not use the time or random numbers.
- It checks the trains 10 times each second, also during pause.
- If the function has an error, or returns a picture that the prop does not have, the signal shows its standard aspect. A sign shows the picture of its signal. The log file shows the first error of each rule.
- A section starts at a main signal and ends at the next one, or after about 1 km (64 tiles).
- All branches of a switch belong to the section. `s.free` and `s.next_value` come from the branch with the fewest free sections. If these are equal, `s.next_value` is the lowest value that is not 0.

### More examples

German H/V signals. The value of a main signal is the speed after it, in km/h:

```lua
local function is_slow(speed)
   return speed > 0 and speed <= 60
end

-- Main signal: 1 = Hp 0 (red), 2 = Hp 2 (green and yellow lamp), 3 = Hp 1 (green)
rail_signals.de_main = function(s)
   if s.free == 0 then return 1 end
   if is_slow(s.value) then return 2 end
   return 3
end

-- Distant signal, flag 0x20: 1 = Vr 2 (yellow and green), 2 = Vr 0 (two yellow lamps), 3 = Vr 1 (two green lamps)
rail_signals.de_distant = function(s)
   if s.free == 0 then return 2 end
   if is_slow(s.next_value) then return 1 end
   return 3
end
```

Here Vr 0 is picture 2 (yellow), because a distant signal also shows this picture without a rule.

A signal that stays red until a train comes:

```lua
rail_signals.red_until_train = function(s)
   if s.free == 0 or not s.approach then return "red" end
   if s.free == 1 then return "yellow" end
   return "green"
end
```

A distant signal on the mast of a main signal is a sign (`0x08`), because the main signal is at the same place. Do not use `de_distant` there, because `s.free` is the number of the main signal:

- 0 = the main signal is red. A German distant signal is then dark.
- 1 = a train is in the section of the next signal: Vr 0.

Use the same pictures as for `de_distant`:

```lua
rail_signals.de_distant_on_main = function(s)
   if s.free == 0 then return "off" end
   if s.free == 1 then return 2 end
   if is_slow(s.next_value) then return 1 end
   return 3
end
```

## Step 6: Place the signal

Put the dark signal and the lamp prop at exactly the same place, with the same orientation. Signs of the signal go there too.

| Distance from the middle of the track | Value |
|---|---|
| Beside the track | 1 m to 13 m |
| Above the track (`0x02`) | at most 3.5 m to the side |
| Height difference between the foot and the track | at most 5 m |
| Between two main signals of one direction, or from a distant signal to its main signal | at least 8 m. The DLL ignores a nearer signal and uses the one after it |

The signal belongs to the nearest track that has trains in its direction. Trains drive the way that the back of the signal looks.

### On a lot

Add both props to the lot in your lot editor, beside the track. This is the easiest way, for example for a station.

The orientation numbers of a lot are not those of a T21, and the directions turn with the lot. Turn both props so that the back of the signal looks the way that the trains drive. Then test the lot in the game.

### On a network tile, with a T21 exemplar

A T21 exemplar puts props on a network tile. It has the exemplar type `0x21`. Our FLEX pieces have one T21 for each tile, in the group `0x89AC5643`. The instance ID is the ID of the tile.

These are the most important properties of the T21 of our piece "Low" on straight double track, `6534284A-89AC5643-5C510000`. It has more, so copy a complete T21 and change it. Do not make one from nothing.

| Property | Value |
|---|---|
| `0x00000010` Exemplar Type | `0x21` |
| `0x00000021` Exemplar ID | `0x5C510000` |
| `0xC9A5A1BE` NetworkPieceID | `0x5C510000` |
| `0x88EDC793` zone types, `0x88EDC795` wealth types | all |
| `0xEC3BD470` RotationsAllowed, `0xCC3E4755` FlipsAllowed | `0x0F`, `0x00` |
| `0x88EDC900` first prop: dark signal | see below |
| `0x88EDC901` second prop: lamps | see below |

Each prop is a property of its own, from `0x88EDC900` up, with 13 Uint32 values:

| Value | Example | Meaning |
|:---:|---|---|
| 1 | `0x00000001` | 1 = prop |
| 2 | `0x00000000` | Level of detail |
| 3 | `0x00000003` | Orientation, 0 to 3 |
| 4 | `0x0001999A` | x in metres times 65536, here 1.6 m |
| 5 | `0x00000000` | Height above the ground, times 65536 |
| 6 | `0x00080000` | z in metres times 65536, here 8 m |
| 7 to 10 | `0x0001199A`, `0x00078000`, `0x0002199A`, `0x00088000` | Box around the prop: lowest x, lowest z, highest x, highest z |
| 11 | `0x00000000` | Not used here |
| 12 | `0x5C510000` | Number of the object. Each object of the T21 needs its own |
| 13 | `0x4E4E1948` | Instance ID of the prop |

- The tile goes from 0 to 16 m. On a tile that is not turned, x runs to the west and z runs to the north. So x = 1.6 m is 6.4 m east of the middle.
- At orientation 3, the signal is for trains to the north. 0 = east, 1 = south, 2 = west.
- On diagonal track, a signal that is turned 45 degrees clockwise is for trains to the southeast at orientation 0, southwest at 1, northwest at 2 and northeast at 3.
- To add a prop, add the property `0x88EDC902`, and so on.
- The game uses one T21 for each tile. If two packages have the same T21, the one that loads last wins.
- Tiles that are already in a city keep their old props. Place the piece again to get the new ones.

### Replace the signals of our FLEX pieces

This is the easiest way to get FLEX pieces with your signals. You do not have to write RUL files. The player must install three packages of ours:

- `Rail_Signals.dat`: the tiles and their T21 exemplars.
- `Rail_Signals_RUL.dat`: full copies of the RULs of one NAM installation, with our pieces. It must fit the NAM of the player and load after it. After a NAM update, it must be built again.
- `Belgian-Signals.dat`: the gantries, and the signals of all tiles that you do not replace.

1. Find the tile in the tables below.
2. Copy its T21 to your own package. Copy the one for single track too: its ID is the ID of the tile + `0x80`.
3. Read value 13 of each prop, and find out what it is. The next table shows the order.
4. Change value 13 to your dark signal and your lamp prop. On diagonal tiles, use your turned props.
5. Delete the signs that you do not need. Add a property for each sign of yours, with a new number in value 12.
6. Let your package load after `Rail_Signals.dat`.

| Piece | Props in the T21 |
|---|---|
| Low, Tall | Dark signal, lamps |
| Tall, with V and speed | Dark signal, lamps, V, digit |
| Gantry | Gantry, dark signal, lamps |
| Tiles beside a wide gantry | Dark signal, lamps |
| Both directions, or with counterflow signals | A dark signal and lamps for each signal |

- **Side of the track:** our signals stand on the right (flag `0x00`), and those on a gantry hang above the track (`0x02`). If you keep the place, use the same flag, also for a British signal.
- **Signal on the left (`0x01`):** also move the props. On straight track, the new value 4 is `0x00100000` minus the old one. The new value 7 is `0x00100000` minus the old value 9, and the new value 9 is `0x00100000` minus the old value 7. On diagonal track, change values 4 and 6 and the box. Keep the prop inside the tile.
- **Lamps that never change:** the lamps of "Low, always red" and of the counterflow signals have no property `0x4E4E1DF0`. They have the red effect in states 0 and 1.

| Piece | Straight track | Diagonal track |
|---|---|---|
| Low | `0x5C510000` | `0x5C512000` |
| Low, with counterflow signal | `0x5C510100` | `0x5C512100` |
| Low, both directions | `0x5C510200` | `0x5C512200` |
| Low, both directions with counterflow signals | `0x5C510300` | - |
| Low, always red | `0x5C510400` | `0x5C512300` |
| Tall | `0x5C510500` | `0x5C512400` |
| Tall, with counterflow signal | `0x5C510600` | `0x5C512500` |
| Tall, with V and speed 40 to 90 | `0x5C510700` to `0x5C510C00` | `0x5C512600` to `0x5C512B00` |
| Gantry | `0x5C510D00` | `0x5C512C00` |
| Gantry, with counterflow signal | `0x5C510E00` | `0x5C512D00` |
| Gantry, both directions | `0x5C510F00` | `0x5C512E00` |
| Gantry, both directions with counterflow signals | `0x5C511000` | `0x5C512F00` |

The straight gantries over 2 and 3 double tracks have more than one tile. Change the T21 of the gantry tile and of the tiles beside it. Each of these tiles also has a version for single track: its ID + `0x80`. The diagonal gantry is one tile, and has no version for single track.

| Kind | Over 2, straight | Over 3, straight | Tiles beside them, straight | Over 2, diagonal |
|---|---|---|---|---|
| One direction | `0x5C514000` | `0x5C514400` | `0x5C514800` | `0x5C516000` |
| With counterflow signals | `0x5C514100` | `0x5C514500` | `0x5C514900` | `0x5C516100` |
| Both directions | `0x5C514200` | `0x5C514600` | `0x5C514A00` | `0x5C516200` |
| Both, with counterflow signals | `0x5C514300` | `0x5C514700` | `0x5C514B00` | `0x5C516300` |

The preview and the menu icon still show our signal. The preview is a model of its own: the ID of the first tile + 5.

### Make your own FLEX pieces

This needs knowledge of the NAM. For each piece you need:

1. A new tile ID: a copy of the texture (or model) and the paths of the rail tile, and a T21.
2. RUL0: the piece, its preview and its place in a TAB loop.
3. RUL1: a line for each rotation. Our pieces put a hidden network (Ground Highway) over the rail, and the pattern of the two networks selects the tile.
4. RUL2: the rules between your tile and the tiles beside it, if they change it.

Use IDs that you reserved. RUL files are complete copies, and the game uses only the copy that loads last. So your package must contain the RULs of the NAM version that the player has, and load after the NAM. If the player also uses our pieces, your RULs must also contain our lines from `Rail_Signals_RUL.dat`.

## Step 7: Test it

1. Install the DLL, your package and the dark signals.
2. Place a signal beside a track with trains.
3. Pause the game. The lamps must stay on.
4. Look at the front from both sides, at zooms 3, 4 and 5, by day and by night.
5. Save the city and load it again. Then look at the log file `Documents\SimCity 4\Logs\memo.better-trains.log`.

The DLL lists the signals without a track only when a city loads. The list does not have signs and counterflow signals. Errors in rules are in the log immediately.

| What you see | Cause | What to do |
|---|---|---|
| No lamps at all | The game does not find the effect | Compare the names in the prop with the names in the `.fx` file |
| No lamps at all, and the names are correct | The DLL does not run, or it ignores the prop | Check that the game wrote a new log file. Check that the prop has `0x4E4E1DF0` (also if the value is 0) and all 8 properties from `0xC98204B8` to `0xC98204BF` |
| A sign without a rule is dark when its signal shows picture 4 to 7 | The sign does not have this picture. The log does not show this | Add both properties of the picture to the sign, and leave no gap. Or give the sign its own rule |
| No lamps on a lot | The lot has no power | Connect the lot to power |
| The lamps are dark in one picture only | The effect name of that state is wrong | Correct that property |
| "it returned 5, but this prop has effects only for 1 to 4" in the log | The prop does not have this picture, or a property before it is missing | Add both properties of the picture, and leave no gap |
| The signal is always red. A distant signal without a rule is always yellow | It found no track, or the trains drive the other way | Save the city, load it again and look in the log. Check the orientation, the side flag, the distance and the height |
| A counterflow signal is always red | The trains use its track in one direction only | This is correct |
| A sign never changes | It does not find its signal | Use the same place, orientation and `0x10` flag |
| "no package has this rule" in the log | The name is wrong, the file has an error, or another file has the same number in its first line | Write only the name in the property. Check the first line and the group of the Lua file |
| "it must return ..." in the log | The function returned something else, or nothing | Check that each way through the function has a `return` |
| Lamps flicker | Two lamps have the same x, or particles overlap | Use different x values, and the same time in `life` and `-loop` |

If a rule has an error, change the Lua file and start the game again.

## What is not possible

- The signals do not stop the trains of the game. They only show what the trains do.
- A signal does not know the way of a train after a switch. The game selects the way at each switch.
- `s.free` counts trains, not aspects. If a rule shows red for another reason, the signals before it do not change.
- A rule cannot see other signals or trains, only its 4 fields.
- Trams, el-trains, monorail and subway do not work. The DLL looks only at rail paths and at the trains on them.

## IDs

Get your own range of IDs, and use it for models, textures, props, effects and Lua files. The IDs in the examples (`0x12345678` and similar) are not real ones.
Never change the ID of a prop that you have released: saved cities use it.

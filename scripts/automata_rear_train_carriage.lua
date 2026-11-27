--#-package:1A4EFFB0# -- package signature
----------------------------------------------------------------------
-- This file defines occupant groups for rear carriages of train automata, for
-- use with Better Trains.

automata_group.commute_train_rear_carriage = TTT
{
   _parent = automata_group.train,
   group_id = "0x7efce0ef",
   class_id = "0x4a416254",  -- cSC4TrainCar
}

automata_group.el_train_rear_carriage = TTT
{
   _parent = automata_group.train,
   group_id = "0x9e6621f9",
   class_id = "0x4a416254",  -- cSC4TrainCar
}

automata_group.monorail_rear_carriage = TTT
{
   _parent = automata_group.train,
   group_id = "0xd82d34a1",
   class_id = "0x4a416254",  -- cSC4TrainCar
}

automata_group.subway_rear_carriage = TTT
{
   _parent = automata_group.train,
   group_id = "0x68415ab9",
   class_id = "0x4a416254",  -- cSC4TrainCar
}

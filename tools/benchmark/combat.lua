-- The port's benchmark, the battle's part: the armies hold their places while
-- the player's hero casts the big spells one after another.
function mark(s) print("BENCH "..s); end;
function Prepare() mark("battle-prepare"); EnableCinematicCamera(nil); end;
-- Everyone skips the turn until one of the player's creatures has it: it waits
-- for an order that never comes, its reachable cells marked, as in a real turn.
function UnitMove(unit)
	if IsAttacker(unit) and IsCreature(unit) then return nil; end;
	return not nil;
end;
function cast(name, t)
	SetUnitManaPoints(GetAttackerHero(), 500); mark(name);
	if name == "spell-meteor" then UnitCastAreaSpell(GetAttackerHero(), SPELL_METEOR_SHOWER, 11, 4); end;
	if name == "spell-fireball" then UnitCastAreaSpell(GetAttackerHero(), SPELL_FIREBALL, 11, 7); end;
	if name == "spell-armageddon" then UnitCastGlobalSpell(GetAttackerHero(), SPELL_ARMAGEDDON); end;
	sleep(t);
end;
function spells()
	mark("battle"); sleep(250);
	cast("spell-meteor", 130); cast("spell-fireball", 90); cast("spell-armageddon", 180);
	mark("end");
end;
function Start() startThread(spells); end;

-- The port's benchmark, the map's part: the same views, town and battle every
-- time. A section starts at its mark (native/bench.c puts it in the host's log).
function mark(s) print("BENCH "..s); end;
function view(name, x, y, floor, dist, pitch, yaw, t)
	mark(name); MoveCamera(x, y, floor, dist, pitch, yaw); sleep(t);
end;
function bench()
	OpenCircleFog(82, 78, GROUND, 40, PLAYER_1); OpenCircleFog(48, 22, UNDERGROUND, 40, PLAYER_1);
	DeployReserveHero("Maeve", 83, 73, 0);
	for i, c in {CREATURE_ARCHDEVIL, CREATURE_BALOR, CREATURE_HORNED_DEMON, CREATURE_INFERNAL_SUCCUBUS, CREATURE_FRIGHTFUL_NIGHTMARE} do
		AddHeroCreatures("Oddrema", c, 400);
	end;
	for i, s in {SPELL_ARMAGEDDON, SPELL_METEOR_SHOWER, SPELL_FIREBALL} do TeachHeroSpell("Oddrema", s); end;
	ChangeHeroStat("Oddrema", STAT_KNOWLEDGE, 60); ChangeHeroStat("Oddrema", STAT_MANA_POINTS, 600);
	sleep(5);
	view("map-near", 82, 78, GROUND, 30, 0.9, 0, 35);
	view("map-far", 82, 78, GROUND, 90, 1.1, 0, 40);
	view("map-pan", 60, 60, GROUND, 90, 1.1, 0.8, 35);
	view("map-pan2", 40, 80, GROUND, 90, 1.1, 1.6, 35);
	-- The map's time stands still in the town: the next mark is the way out.
	mark("town"); MakeHeroInteractWithObject("Oddrema", "BenchTown"); sleep(20);
	mark("battle-load");
	StartCombat("Oddrema", nil, 7, CREATURE_ARCHANGEL, 200, CREATURE_PALADIN, 200, CREATURE_CLERIC, 300,
		CREATURE_ROYAL_GRIFFIN, 400, CREATURE_SWORDSMAN, 600, CREATURE_MARKSMAN, 600, CREATURE_MILITIAMAN, 900,
		'/Maps/SingleMissions/SS2/bench_combat.xdb#xpointer(/Script)', nil,
		'/Scenes/CombatArenas/Grass_Big_01.xdb#xpointer(/AdventureFlybyScene)');
end;
startThread(bench);

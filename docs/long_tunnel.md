# Long Tunnel (closed)

Area 33 is no longer part of the game. Its military points were the quick way to a rank, so everybody had to run it again at every level, and nobody liked it. The governor's missions pay for that now (docs/missions.md).

- **In the game**: the hut in Clara's camp in the swamp (area 15) still has the sign and the shaft. The sign says that the roof came down, the shaft is choked with rock (`sign()` in `src/base.c`, `tunnel_sign` and `tunnel_shaft` in `zones/15/swamp.itm`). `/goto tunnel`, the rules for areas without healing, and the area's server are gone. There are 29 area servers.
- **Who was saved in it** comes back in that hut, at 225,61, with everything he had. A rest point in the tunnel moves there as well (`save_leave_closed()` in `src/save.c`). His record of tunnels done (`DRD_TUNNEL_PPD`) stays in his save, unread.
- **The material** is in `retired/long_tunnel/`: the driver `tunnel.c`, the map, the monsters and the items. Nothing builds or loads it. To use the look elsewhere, for example as a kind of random dungeon, take `tunnel.map` and `tunnel.pre` from there. To open the area again, move `tunnel.c` to `src/` and the rest to `zones/33/`, and take back the commit that closed it. Driver numbers, item IDs and the area's number stay reserved.

## As it was

Starts at level 10, becomes usable at level 15+, but is really meant for level 25 upwards. HP do not regenerate here, healing, healing potions and Magic Shield are disabled.

You are put into a tunnel that has enemies -10 of your level. You have to choose one of two or tree paths a few times. Path differ in number of
enemies; some are deadends. The layout is randomized, but stays the same for every character and level, so you can memorize it.

At the end of the tunnel are two poles and a door. The door leads to the next section of the tunnel, which will be one level higher.

Or you can choose one of the poles to exit the tunnels and get either experience or military points. Choosing experience you get 10% of the experience value of that tunnel's level. 

This makes tunnels much less valuable at lower levels: At level 20, you only get 1.3% of a level (10% of 13.5%) for the first tunnel, while at level 50 you get 5.1% of a level.

If you can finish fives tunnels, a tunnel at -5 your level gives 4.3% to a level 20, and 7.3% to a level 50.

Choosing military points always fives a flat 50 mil-pts, making this a very quick way to level your rank, especially at lower levels.

Overall, the intention of this area was a test of skill (and memorization of the correct path) that was supposed to give you a significant boost to your exp or mil-pts ONCE.

While you can get the rewards for the same tunnel segment up to 20 times, they diminish quickly. The second time gives you 1/2, then 1/3, 1/4, etc. This was mainly meant as a consolation price if you make an attempt to go deeper but realize you cannot reach the end the next segment.

_Changed to: You get 100%, 80%, 60&, 50% of the experience for the first four times you do a section, then nothing. You also get experience for any lower section up to -10 your level that you haven't solved four times yet. You can no longer enter tunnels of a higher level than your own._


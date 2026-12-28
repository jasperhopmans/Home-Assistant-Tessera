# Office desk

One tile for a home office: the light with four presets, the music, a focus timer, the heating and the doorbell.

## Set up

1. In Home Assistant, go to **Settings > Devices & services > Helpers** and create a **Timer** called Focus.
2. Add the plugin to your screen in Tessera and let it build.
3. In Layout, place the **Office desk** tile. On a 4-inch screen give it the whole page.
4. In the tile's settings, choose your light, music player, focus timer, heating and doorbell. A part you leave empty
   does not show.
5. For a pop-up when someone rings, open **Events** in Tessera and choose **Create a doorbell automation**. The tile
   itself only shows the doorbell while its page is open.

## Good to know

- **Presets:** Focus is 5000 K at 100 %, Call 4000 K at 70 %, Relax 2700 K at 40 %, Evening 2200 K at 15 %. The lamp
  must be able to change its white shade.
- **Your own scenes:** choose up to four scenes (Hue scenes work) and they take the place of the presets, under their own
  names. A room's name in front is left out: "Office Relax" shows as "Relax".
- **Start** starts the timer, uses the light of the first key (you can turn that off) and runs a script or scene if you chose
  one, for example to start a playlist.
- **All off** turns the light off, pauses the music and cancels the timer. It leaves the heating alone.
- On a tile that is too small for everything, the presets go first, then the heating.
- It uses no internet service of its own.

## A message when the focus time is over

Paste this as a new automation in Home Assistant, with the name of your own timer:

```yaml
alias: Focus finished
triggers:
  - trigger: event
    event_type: timer.finished
    event_data:
      entity_id: timer.focus
actions:
  - event: esp_screens_show_alert
    event_data:
      title: "Take a break"
      icon: bell
      color: green
      flash: true
```

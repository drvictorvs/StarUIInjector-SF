# Food and drink pictograms

277 icons for Starfield.esm's food and drinks (the items with the `InventoryCategoryAidFood` keyword: food per `VendorFood`, drinks per `VendorDrink`, quest items included). Each is a 64 x 64 SVG of one white compound path, filled even-odd, drawn as an original pictogram (no game textures or screenshots); flavors and fillings are symbolic cut-outs.

`Items.csv` maps each icon to its record: FormID, English name, EditorID, group (`Food`, `Drinks`), SVG, the record's model, and the color its icon is tinted in the menus (`RRGGBB`, after what the food or drink looks like: its contents rather than its packaging, such as a pale lager, a red wine, a salmon sushi roll or a green superfood paste).

`../build_food.py` turns them into the icon library `Data/Interface/StarUIInjector/SettledSystemsFood.swf` and the rule file `Data/SFSE/Plugins/StarUIInjector/SettledSystemsFood.ini`, whose `[ItemIcons]` give each item its icon and color while it keeps StarUI's food tag (and its place in StarUI's sidebar).

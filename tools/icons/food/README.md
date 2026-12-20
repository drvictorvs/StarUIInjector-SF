# Food and drink pictograms

277 icons for Starfield.esm's food and drinks (the items with the `InventoryCategoryAidFood` keyword: food per `VendorFood`, drinks per `VendorDrink`, quest items included). Each is a 64 x 64 SVG of one white compound path, filled even-odd, drawn as an original pictogram (no game textures or screenshots); flavors and fillings are symbolic cut-outs.

`Items.csv` maps each icon to its record: FormID, English name, EditorID, group (`Food`, `Drinks`), SVG and the record's model.

`../build_food.py` turns them into the icon library `Data/Interface/StarUIInjector/SettledSystemsFood.swf` and the rule file `Data/SFSE/Plugins/StarUIInjector/SettledSystemsFood.ini`.

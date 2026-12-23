#!/usr/bin/env python3
"""Generate a fixed dispatch body. Only the numeric route is supplied at runtime."""
import json
from pathlib import Path
root = Path(__file__).resolve().parents[1]
qml = (root/'resources/astrapod/SonyClassic.qml').read_text(encoding='utf-8')
output = root/'build/sony-audio/sony-classic-body.js'
output.write_text('''try {
var children = swipeItem.parent.children;
for(var i=0;i<children.length;i++) if(children[i].objectName==="ZX300SonyClassic") children[i].destroy();
var o=Qt.createQmlObject('''+json.dumps(qml)+''',swipeItem.parent,"ZX300SonyClassic.qml");
o.rootItem=swipeItem.parent; o.swipe=swipeItem; o.route=route; o.routing=true;
return "ZX300_SONY_"+"STARTED_"+tag;
} catch(e) { return "ZX300_SONY_ERROR: "+String(e); }
''', encoding='utf-8')
print(output)

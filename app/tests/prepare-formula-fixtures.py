"""Generate disposable native-ink fixtures; contains no personal documents."""
import gzip
from pathlib import Path
import sys
import xml.etree.ElementTree as ET


def prepare(root):
    root.mkdir(parents=True,exist_ok=True)
    equation=[[(100,130),(120,150)],[(120,130),(100,150)],[(126,117),(129,113),(135,113),(138,117),(126,126),(139,126)],[(151,135),(151,150)],[(144,143),(159,143)],[(172,133),(177,129),(177,150)],[(192,135),(208,135)],[(192,143),(208,143)],[(222,133),(226,129),(232,129),(236,134),(232,140),(221,150),(238,150)]]
    negative=[[(100,100),(120,90),(140,100),(120,110),(100,100)],[(180,100),(190,115),(200,100),(180,100)]]
    for name,lines in [("fixture.xopp",equation),("negative.xopp",negative)]:
        if (root/name).exists():
            raise FileExistsError("Use a new test directory; existing ink is preserved")
        doc=ET.Element("xournal",{"creator":"Archey isolated QA","fileversion":"4"})
        ET.SubElement(doc,"title").text="Automated formula fixture"
        page=ET.SubElement(doc,"page",{"width":"842","height":"595"})
        ET.SubElement(page,"background",{"type":"solid","color":"#ffffffff","style":"plain"})
        layer=ET.SubElement(page,"layer")
        for points in lines:
            ET.SubElement(layer,"stroke",{"tool":"pen","color":"#000000ff","width":"1.2"}).text=" ".join(str(v) for point in points for v in point)
        with gzip.open(root/name,"wb") as stream:
            stream.write(ET.tostring(doc,encoding="utf-8",xml_declaration=True))


if __name__=="__main__":
    prepare(Path(sys.argv[1]))

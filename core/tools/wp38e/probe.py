import sys, os, json, UnityPy
from UnityPy.helpers.TypeTreeGenerator import TypeTreeGenerator
data, lib = sys.argv[1], sys.argv[2]
gen = TypeTreeGenerator("2019.4.18f1")
for f in sorted(os.listdir(lib)):
    if f.endswith(".dll") and f != "Assembly-CSharp.dll":
        gen.load_dll(open(os.path.join(lib, f), "rb").read())
for f in ["mscorlib.dll", "System.dll", "System.Core.dll", "System.Xml.dll", "Mono.Security.dll", "System.Configuration.dll", "System.Security.dll"]:
    gen.load_dll(open(os.path.join(data, "Managed", f), "rb").read())
env = UnityPy.load(data + "/resources.assets", data + "/globalgamemanagers.assets")
env.typetree_generator = gen
for o in env.objects:
    if o.type.name == "GameObject":
        d = o.read()
        if d.m_Name in ("PA_A", "PA_I"):
            print("==", d.m_Name)
            for c in d.m_Component:
                comp = c.component.deref()
                if comp.type.name == "MonoBehaviour":
                    t = comp.read_typetree()
                    s = comp.parse_monobehaviour_head().m_Script.deref().read()
                    print(s.m_ClassName, json.dumps(t)[:1500])

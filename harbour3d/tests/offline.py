"""Exercise the asset pipeline without starting Blender."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from harbour.architecture import Architecture
from harbour.lighting import bake_ground, StaticLightField
from harbour.visibility import rectangles, shadows
from harbour.mesh_checks import check_face, separated, outward
from harbour.normals import SmoothFans
from harbour.uv_metrics import audit, metric
from harbour.texture_data import samples
from harbour.components import part_lod, runs

class GeometryTests(unittest.TestCase):
    def test_whole_shell_lod(self):
        # A small face welded to the body via a UV seam must survive.
        p=[(0,0,0,0),(2,0,0,0),(0,2,0,0),(0,0,0,0),(.1,0,0,0),(0,.1,0,0)]
        p+=[(1,1,0,0),(1.1,1,0,0),(1,1.1,0,0)]
        p+=[(x,y,z,1) for x,y,z,_ in p[6:]]
        f=[(0,1,2),(3,4,5),(6,7,8),(9,10,11)]
        self.assertEqual(part_lod(p,f), ([(0,6),(9,12)],[(0,2),(3,4)]))
        self.assertEqual(part_lod(p,f,{2}), ([(0,12)],[(0,4)]))
        self.assertEqual(list(runs([])),[])
        with self.assertRaises(ValueError):
            part_lod(p,[(0,1,12)])

    def test_uv_principal_axes(self):
        xyz = [(0,0,0), (0,2,0), (0,0,1)]
        uv = [(32,32), (32,64), (16,32)]
        self.assertEqual(metric(xyz,uv), (1.,16.,1))
        self.assertEqual(metric(xyz,uv[::-1])[-1], -1)
        self.assertAlmostEqual(metric(xyz,[(0,0),(2,0),(0,.1)])[0],10.)
        # Equal UV area can still hide a severe shear.
        shear = metric(xyz,[(0,0),(2,0),(5,1)])
        self.assertGreater(shear[0],25.)
        self.assertAlmostEqual(shear[1],1.)
        self.assertIsNone(metric(xyz,[(0,0),(0,0),(1,1)])[0])
        self.assertIsNone(metric([xyz[0]]*3,uv)[0])
        with self.assertRaises(ValueError):
            metric(xyz,[(0,0),(float("nan"),1),(1,0)])

    def test_uv_audit(self):
        xyz = [(0,0,0),(1,0,0),(0,1,0)]
        one = ("back",0,xyz,[(0,0),(8,0),(0,8)])
        two = ("back",1,xyz,[(8,8),(0,8),(8,0)])
        report = audit([one,two],8,8,unique=True)
        self.assertFalse(any(report["counts"].values()))
        self.assertEqual(audit([one,one],8,8,unique=True)["counts"]["overlap"],2)
        self.assertEqual(audit([one,one],8,8)["counts"]["overlap"],0)
        bad = ("front",7,xyz,[(0,0),(9,0),(0,1)])
        self.assertEqual(audit([bad],8,8)["faces"][0]["issues"],["outside","stretch"])
        for ss in (1,2,4):
            covered = {(p,sub) for t in (one,two) for p,w,sub in samples(t[3],8,8,ss)}
            self.assertEqual(len(covered),64*ss*ss)

    def test_normals(self):
        def join(split=False, group="skin", edge=2, tilt=(.6,0,.8)):
            fans = SmoothFans()
            p, q, r, s = (0,0,0), (1,0,0), (0,1,0), (1,1,0)
            if split:
                fans.add([0,1,3], [p,q,s], (0,0,1), "skin", 56)
                fans.add([0,3,2], [p,s,r], (0,0,1), "skin", 56)
            else:
                fans.add([0,1,3,2], [p,q,s,r], (0,0,1), "skin", 56)
            fans.add([0,edge,4], [p,r,(-tilt[2],0,tilt[0])], tilt, group, 56)
            return fans.resolve(0)[0]
        self.assertAlmostEqual(join()[0], 1/10**.5)
        for a, b in zip(join(), join(True)):
            self.assertAlmostEqual(a, b)
        self.assertIsNone(join(edge=5))
        self.assertIsNone(join(group="hair"))
        self.assertIsNone(join(tilt=(1,0,0)))

    def test_cap_keeps_hard_edge(self):
        fans = SmoothFans()
        p, q, r, s = (0,0,0), (0,0,1), (1,0,0), (-.8,.6,0)
        fans.add([0,1,2], [p,q,r], (0,1,0), "tin", 55, 10)
        fans.add([0,3,1], [p,s,q], (.6,.8,0), "tin", 55, 11)
        fans.add([0,2,3], [p,r,s], (0,0,-1), "tin", 55, 12)
        normal, faces = fans.resolve(0)
        self.assertEqual(faces, (10,11))
        self.assertEqual(normal[2], 0)

    def test_floor_inset(self):
        mesh = Architecture("threshold")
        mesh.floor_inset("tile",(1,2,5,5),0,(24,20),"mat",(3.8,2.6,4.9,4.3),(21,18),True)
        self.assertEqual((len(mesh.points),len(mesh.faces)),(8,5))
        edges,area = {},0
        for idx,face in enumerate(mesh.faces):
            for i,j in zip(face,face[1:]+face[:1]):
                x,z,_ = mesh.points[i]
                u,v,_ = mesh.points[j]
                area += (x*v-u*z)/2
                key = tuple(sorted((i,j)))
                edges[key] = edges.get(key,0)+1
            if idx < 4:
                for (x,z,_),(u,v),_ in mesh.properties[idx][1]:
                    self.assertAlmostEqual(u,(x-1)/4)
                    self.assertAlmostEqual(v,(z-2)/3)
        self.assertAlmostEqual(area,12)
        self.assertEqual(sorted(edges.values()),[1]*4+[2]*8)
        with self.assertRaises(AssertionError):
            mesh.floor_inset("tile",(0,0,1,1),0,(20,18),"mat",(0,.1,.8,.7),(20,18))

    def test_bay(self):
        mesh=Architecture("cafe")
        mesh.bay("wall",(0,0),(6,0),0,4,(22,9),
                 [(None,2,4,0,2.3,None),("sign",2,4,2.6,3.7,(26,30))])
        self.assertEqual(sum(m=="sign" for m,_,_ in mesh.properties),1)
        total=0
        for i,(_,corners,_) in enumerate(mesh.properties):
            face=[(p[0],p[2]) for p,_,_ in corners]
            total+=abs((face[1][0]-face[0][0])*(face[2][1]-face[1][1]))
            for _,other,_ in mesh.properties[:i]:
                xy=[(p[0],p[2]) for p,_,_ in other]
                self.assertTrue(separated(xy,face) or separated(face,xy))
        self.assertAlmostEqual(total,24-4.6)
        mesh=Architecture("shed")
        mesh.box("metal",0,0,0,4,6,3,(13,9),True)
        self.assertEqual((len(mesh.points),len(mesh.faces)),(8,6))

    def test_packing(self):
        uv=[(0,0),(1,0),(1,1)]
        self.assertTrue(outward((0,0,0),(1,0,0),(1,1,0),(0,0,1)))
        self.assertGreater(check_face([0,1,2],uv),0)
        with self.assertRaises(ValueError):
            check_face([0,0,2],uv)
        with self.assertRaises(ValueError):
            check_face([0,1,2],[(0,0),(1,0),(2,0)])

    def test_visibility(self):
        # Adjacent panels join, while the doorway remains unobstructed.
        panels = [(0,2,0,3),(2,4,0,3),(6,10,0,3),(0,10,3,6)]
        merged = rectangles(panels)
        self.assertIn((0,4,0,3), merged)
        self.assertFalse(any(a < 5 < b and c <= 1 <= d for a,b,c,d in merged))
        try:
            import numpy
        except ImportError:
            self.skipTest("NumPy is included with the Blender exporter")
        boxes = [(-3,1,-1,-2,2,1), (-3,1,1,-2,2,4), (-3,2,0,-2,7,1)]
        wall = (0,1,0,-2,2,0,3)
        result = shadows([(2,1,-1,3,2,1)],boxes,[wall],.1,5)
        self.assertEqual(result.tolist(), [[True,False,False]])
        self.assertFalse(shadows([(-1,1,-1,1,2,1)],boxes,[wall],.1,5).any())

    def test_ambient(self):
        # A roof blocks both the sky and the lamp. A shared seam receives a
        # single spatial sample, even with Blender's vertex rounding noise.
        lights = [(0,0,1,3,1)]
        sky = StaticLightField(lambda *args: None, lights)
        self.assertEqual(sky.probe((0,0,0)) >> 4, 0)
        self.assertGreater(sky.probe((0,0,0)) & 15, 0)
        self.assertEqual(sky.sample((0,0,0)), sky.sample((.0001,0,0)))
        self.assertEqual(len(sky.samples), 1)
        roof = StaticLightField(lambda *args: .25, lights)
        self.assertGreater(roof.probe((0,0,0)) >> 4, 12)
        self.assertEqual(roof.probe((0,0,0)) & 15, 0)

    def test_light(self):
        clear=bake_ground(0,0,[],[])
        self.assertGreater(bake_ground(0,0,[],[(0,0,5,9)])[1],clear[1])
        self.assertGreater(bake_ground(0,0,[(1,-5,4,5,12,0)],[])[2],clear[2])
        self.assertLess(bake_ground(0,0,[],[],1)[0],clear[0])

if __name__=="__main__":
    unittest.main()

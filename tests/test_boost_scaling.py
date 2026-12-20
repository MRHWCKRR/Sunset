"""Host model of Boost nearest-neighbor DMA strip geometry.
Hardware DMA and JPEGDEC execution still need testing on the CYD.
"""
import unittest

def boundary(v, dest, src):
    return (v * dest + src - 1) // src

class BoostScalingTests(unittest.TestCase):
    def test_mcu_horizontal_mapping(self):
        for src, dest in [(320,480),(180,270),(270,270),(240,320),(320,426),(318,477),(240,480)]:
            for block in (8,16,128):
                covered = []
                for x in range(0,src,block):
                    end = min(src,x+block)
                    left,right=boundary(x,dest,src),boundary(end,dest,src)
                    for dx in range(left,right):
                        self.assertTrue(x <= dx*src//dest < end)
                        covered.append(dx)
                self.assertEqual(covered,list(range(dest)))

    def test_partial_strips_fit_two_dma_slots(self):
        for src,dest in [(180,270),(320,480),(270,270),(240,320),(318,477),(241,480)]:
            for step in (8,16):
                rows = []
                capacity=boundary(16,dest,src)
                for y in range(0,src,step):
                    end=min(src,y+step)
                    top,bottom=boundary(y,dest,src),boundary(end,dest,src)
                    self.assertLessEqual(bottom-top,capacity)
                    for sy in range(y,end):
                        a,b=boundary(sy,dest,src),boundary(sy+1,dest,src)
                        self.assertTrue(top<=a<b<=bottom)
                        for dy in range(a,b):
                            self.assertEqual(dy*src//dest,sy)
                            rows.append(dy)
                self.assertEqual(rows,list(range(dest)))

if __name__ == '__main__':
    unittest.main()

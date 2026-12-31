import unittest
from compare_r1882 import classify

class LaunchTests(unittest.TestCase):
    session = "[session 42-100] bytes=12\n"
    event = "[R182] ms=17 pid=42 ppid=1 image=genshinimpact.exe event=image code=00000000\n"

    def test_lifecycle(self):
        for flags,expected in [
            ({}, "incomplete"), ({"live":True}, "running"),
            ({"live":True,"login_verified":True}, "login"),
            ({"previous_session":"42-100"}, "stale"),
            ({"timeout":True},"timeout"), ({"adb_lost":True},"adb_lost"),
            ({"install_failed":True},"install_failed"), ({"otg_lost":True},"otg_lost"),
            ({"android_killed":True},"android_killed")]:
            with self.subTest(flags=flags):
                self.assertEqual(classify(self.session+self.event,flags)["state"],expected)

    def test_mixed(self):
        self.assertEqual(classify(self.session*2)["state"],"mixed")
        self.assertEqual(classify(self.session+self.event.replace("pid=42","pid=43"))["state"],"mixed")
        self.assertEqual(classify(self.event.replace("event=image","event=exit"))["state"],"incomplete")
        self.assertEqual(classify("")["state"],"incomplete")

    def test_exit_never_proves_login(self):
        for code in ["00000000","000008fd"]:
            data=self.session+"Vigil Windows process_exit %d (0x%s)"%(int(code,16),code)
            self.assertEqual(classify(data,{"live":True,"login_verified":True})["state"],"exit")

if __name__=="__main__":
    unittest.main()

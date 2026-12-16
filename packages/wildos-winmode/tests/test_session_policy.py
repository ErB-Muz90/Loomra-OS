"""The guest scripts that keep Remote Desktop's session policies in Windows."""

import os
import unittest


class SessionPolicy(unittest.TestCase):
    def test_upkeep_keeps_the_session_policies_without_emptying_the_key(self):
        here = os.path.dirname(os.path.abspath(__file__))
        for name in ("speed.ps1", "gpu-driver.ps1"):
            with open(os.path.join(here, "..", "guest", name), encoding="utf-8") as f:
                text = f.read()
            # New-Item -Force recreates a registry key that exists, empty.
            for line in text.splitlines():
                if line.strip().startswith("New-Item -Path $tsp"):
                    self.fail(f"{name}: {line.strip()}")
        with open(os.path.join(here, "..", "guest", "speed.ps1"), encoding="utf-8") as f:
            speed = f.read()
        for policy in ("RemoteAppLogoffTimeLimit", "MaxDisconnectionTime", "MaxIdleTime"):
            self.assertIn(policy, speed)
        self.assertIn("$version = '3'", speed)


if __name__ == "__main__":
    unittest.main()

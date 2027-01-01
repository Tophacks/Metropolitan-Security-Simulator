"""What a minister's decisions cost, each one alone. Documentation/ESTABLISHMENT.md describes them."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import test_alpha_playthrough as playthrough


class Budget(playthrough.CityTestCase):
    scenario_args = ["--town12"]

    def begin(self, seed):
        self.stop_server()
        self.seed = seed
        self.setUp()

    def days(self, n):
        for _ in range(n):
            self.assertNotIn("error", self.call("api/skip", {"hours": 24}))

    def test_dismissing_a_chief_costs_money_at_once(self):
        for seed in (4, 20, 21):  # in the first two, a wrecked vehicle hides it by the end of a week
            self.begin(seed)
            before = self.state()
            self.command("dismiss_leader", a=0, b=0)
            after = self.state()
            self.assertEqual(after["now"], before["now"])
            paid = before["agencies"][0]["balance"] - after["agencies"][0]["balance"]
            self.assertGreater(paid, 50_000, seed)
            self.assertEqual(before["agencies"][1]["balance"], after["agencies"][1]["balance"])

    def test_a_smaller_share_is_felt_with_the_next_monthly_payment(self):
        for seed in (5, 20):
            balance = {}
            for share in (None, 0.02):
                self.begin(seed)
                if share:
                    self.command("set_budget_share", a=0, x=share)
                self.days(29)
                month = self.state()["agencies"][0]["balance"]
                self.days(1)
                balance[share] = month, self.state()["agencies"][0]["balance"]
            self.assertEqual(balance[None][0], balance[0.02][0], "nothing changes before the payment")
            self.assertGreater(balance[None][1] - balance[0.02][1], 1_000_000, seed)

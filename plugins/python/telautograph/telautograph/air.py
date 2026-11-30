"""What Telautograph puts on the air, paced: a few messages at a time on
each path, the rest waiting here, so Ragtime's queue never fills; and
what Ragtime couldn't send, tried again when it says it may. A sealed
message is followed until its seal has gone."""

IN_FLIGHT = 3       # messages handed to Ragtime and not yet gone, per path


class Job:
    """One message: its path, bytes and notice, the board it is for, and
    `on_gone(outgoing)` once it is on the air. Sent `sealed` on D2G,
    `on_sealed(outgoing)` once its seal has gone. `ride_s` (D2G, unsealed)
    lets it wait that long for a burst that goes anyway."""

    def __init__(self, path, data, board=None, to=None, notice=None, on_gone=None, on_lost=None, sealed=False,
                 on_sealed=None, ride_s=0):
        self.path = path
        self.data = data
        self.board = board
        self.to = to
        self.notice = notice
        self.on_gone = on_gone
        self.on_lost = on_lost
        self.sealed = sealed and path == "broadcast"
        self.on_sealed = on_sealed
        self.ride_s = ride_s if path == "broadcast" else 0
        self.out = None
        self.parked = None      # why it waits for Ragtime: "after" or "when_ready"


class Air:
    def __init__(self, plugin):
        self.plugin = plugin
        self.waiting = []           # Jobs not yet handed over
        self.flying = []            # handed over, not yet gone
        self.parked = []            # refused for now: tried again later

    def send(self, job):
        self.waiting.append(job)
        self.pump()

    def pump(self):
        for job in list(self.waiting):
            if sum(1 for j in self.flying if j.path == job.path) >= IN_FLIGHT:
                continue
            self.waiting.remove(job)
            self.flying.append(job)
            job.out = self.plugin.send(job.data, path=job.path, to=job.to, notice=job.notice, sealed=job.sealed,
                                       ride_s=0 if job.sealed else job.ride_s,
                                       on_state=lambda out, job=job: self._state(job, out))

    def _state(self, job, out):
        if out.state == "sealed":
            if job.on_sealed is not None:
                job.on_sealed(out)
            return
        if out.gone:
            if job in self.flying:
                self.flying.remove(job)
                if job.on_gone is not None:
                    job.on_gone(out)
                self.pump()
            return
        if out.rejected:
            if job in self.flying:
                self.flying.remove(job)
            if out.reason == "no_seals":
                # The operator turned sealing off: it goes unsealed.
                job.sealed = False
                self.waiting.append(job)
            elif out.retry == "after":
                job.parked = "after"
                self.parked.append(job)
                self.plugin.after(max(1.0, out.after_s or 5.0), self._unpark, job)
            elif out.retry == "when_ready" and not (job.path == "session" and out.reason in ("no_session",
                                                                                          "session_ended")):
                job.parked = "when_ready"
                self.parked.append(job)
            else:
                # Not as it is, or a ragchew gone: a catch-up in the next
                # ragchew sends what the far end lacks.
                self.plugin.log("a message didn't go: %s" % out.reason)
                if job.on_lost is not None:
                    job.on_lost(out)
            self.pump()

    def _unpark(self, job):
        if job in self.parked:
            self.parked.remove(job)
            job.parked = None
            self.waiting.append(job)
            self.pump()

    def ready(self, transport):
        """Ragtime's transport changed: what waited for it goes again."""
        for job in list(self.parked):
            if job.parked == "when_ready" and transport.ready(job.path):
                self._unpark(job)

    def session_over(self):
        """The ragchew ended: what was for it is dropped."""
        for jobs in (self.waiting, self.parked):
            for job in [j for j in jobs if j.path == "session"]:
                jobs.remove(job)
                if job.on_lost is not None:
                    job.on_lost(None)

    def drop(self, board):
        """A board deleted: what waits for it never goes. What Ragtime has
        already been handed goes on."""
        for jobs in (self.waiting, self.parked):
            jobs[:] = [j for j in jobs if j.board is not board]

    def going(self, board):
        """The jobs for a board not yet on the air, with why: [(job, why)]."""
        out = []
        for job in self.waiting + self.flying + self.parked:
            if job.board is not board:
                continue
            if job.out is not None and job in self.flying:
                why = job.out.why or job.out.state
            elif job in self.parked:
                why = "waiting to try again"
            else:
                why = "waiting its turn"
            out.append((job, why))
        return out

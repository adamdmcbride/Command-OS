// SPDX-License-Identifier: GPL-2.0
//! Opt in only for short work on two reserved workers. Longer stalls park.
use std::{
    sync::mpsc::{Receiver, RecvTimeoutError, TryRecvError},
    time::{Duration, Instant},
};

pub fn receive<T>(rx: &Receiver<T>, until: Instant, paired: bool) -> Result<T, RecvTimeoutError> {
    if paired {
        // Limit work even on hosts where the spin hint acts as a no-op.
        let start = Instant::now();
        if start >= until {
            return Err(RecvTimeoutError::Timeout);
        }
        let limit = (start + Duration::from_micros(2)).min(until);
        for _ in 0..64 {
            if Instant::now() >= limit {
                break;
            }
            match rx.try_recv() {
                Ok(x) => return Ok(x),
                Err(TryRecvError::Disconnected) => return Err(RecvTimeoutError::Disconnected),
                Err(TryRecvError::Empty) => std::hint::spin_loop(),
            }
        }
    }
    let left = until
        .checked_duration_since(Instant::now())
        .ok_or(RecvTimeoutError::Timeout)?;
    rx.recv_timeout(left.min(Duration::from_secs(1)))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{sync::mpsc::sync_channel, thread};

    #[test]
    fn timeout_and_disconnect() {
        for paired in [false, true] {
            let (tx, rx) = sync_channel(1);
            tx.send(7).unwrap();
            let past = Instant::now() - Duration::from_secs(1);
            assert_eq!(receive(&rx, past, paired), Err(RecvTimeoutError::Timeout));
            let until = Instant::now() + Duration::from_secs(1);
            assert_eq!(receive(&rx, until, paired), Ok(7));
            assert_eq!(
                receive(&rx, Instant::now() + Duration::from_millis(2), paired),
                Err(RecvTimeoutError::Timeout)
            );
            drop(tx);
            assert_eq!(
                receive(&rx, Instant::now() + Duration::from_secs(1), paired),
                Err(RecvTimeoutError::Disconnected)
            );
        }
    }
    #[test]
    fn delayed_sender() {
        let (tx, rx) = sync_channel(1);
        let worker = thread::spawn(move || {
            thread::sleep(Duration::from_millis(2));
            tx.send(17).unwrap();
        });
        assert_eq!(
            receive(&rx, Instant::now() + Duration::from_secs(1), true),
            Ok(17)
        );
        worker.join().unwrap();
    }
}

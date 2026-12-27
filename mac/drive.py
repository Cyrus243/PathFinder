"""Drive the rover from a computer keyboard.

    pip install pygame-ce
    python3 mac/drive.py <rover ip>

Works with the C++ rover program and with the Python main.py. The messages are
described in protocol.md. When pathfinder-camera runs on the rover, the window
also shows its live video, and R starts and stops a recording on the rover.
"""
import argparse
import io
import socket
import sys

import pygame

from video import VideoLink

PORT = 3000
SEND_INTERVAL_MS = 100

BUTTON = (1, 2, 1)
LEFT_JOYSTICK = (1, 2, 3)
HEARTBEATS = (1, 2, 16)

CROSS = 16
SQUARE = 32
CIRCLE = 64

ARC = 30  # degrees off straight ahead; beyond 45 the Python rover steers wrongly

HELP = [
    "Arrows or WASD: drive and steer",
    "Q, E: spin left, right in place",
    "1 to 7: speed",
    "Space: stop, whoever drives     Esc: quit",
    "R: record     L: re-measure light",
]

VIDEO_SIZE = (768, 432)
WINDOW_SIZE = (800, 620)
RED = (235, 70, 60)
GREY = (150, 150, 150)
WHITE = (230, 230, 230)


def frame(command, button=0, joystick=0):
    body = bytes([0xFF, *command, 0, button, joystick, 0])
    return bytes([len(body)]) + body


def joystick_byte(angle, radius):
    """Angle in 15 degree steps in the high 5 bits, radius 0-7 in the low 3."""
    return (angle // 15) << 3 | radius


LET_GO = frame(LEFT_JOYSTICK)
STOP = frame(BUTTON, button=CROSS)


def command_for(forward, back, left, right, spin_left, spin_right, speed):
    """The frame to send for the keys being held."""
    if forward == back:
        if forward or spin_left == spin_right:
            return LET_GO
        return frame(BUTTON, button=SQUARE if spin_left else CIRCLE)
    steer = int(right) - int(left)
    angle = 90 - ARC * steer if forward else 270 + ARC * steer
    return frame(LEFT_JOYSTICK, joystick=joystick_byte(angle, speed))


def read_keys(speed):
    keys = pygame.key.get_pressed()
    if not pygame.key.get_focused():
        return LET_GO
    if keys[pygame.K_SPACE]:
        return STOP
    return command_for(
        keys[pygame.K_UP] or keys[pygame.K_w],
        keys[pygame.K_DOWN] or keys[pygame.K_s],
        keys[pygame.K_LEFT] or keys[pygame.K_a],
        keys[pygame.K_RIGHT] or keys[pygame.K_d],
        keys[pygame.K_q],
        keys[pygame.K_e],
        speed,
    )


def video_line(status, connected):
    """The text and colour describing the camera, under the video."""
    if not connected:
        return "Video: not connected", GREY
    if status is None:
        return "Video: connected", WHITE
    if status.get("error"):
        return f"Recording error: {status['error']}", RED
    if status.get("recording"):
        seconds = int(status.get("seconds", 0))
        text = (f"REC {seconds // 60:02d}:{seconds % 60:02d}  {status.get('large_frames', 0)} frames"
                f"  {status.get('dropped', 0)} dropped")
        if not status.get("motors"):
            text += "  (no motor feed)"
        return text, RED
    return "Video: R to record", WHITE


def draw(screen, font, host, speed, picture, status, connected):
    screen.fill((24, 26, 30))
    video_area = pygame.Rect((16, 10), VIDEO_SIZE)
    if picture is not None:
        screen.blit(pygame.transform.smoothscale(picture, VIDEO_SIZE), video_area)
    else:
        pygame.draw.rect(screen, (40, 42, 48), video_area)
    text, colour = video_line(status, connected)
    lines = [(text, colour), (f"Connected to {host}     Speed {speed}/7", WHITE)]
    lines += [(line, WHITE) for line in HELP]
    for i, (line, line_colour) in enumerate(lines):
        screen.blit(font.render(line, True, line_colour), (24, video_area.bottom + 10 + i * 24))
    pygame.display.flip()


def drive(rover, host, video):
    pygame.init()
    screen = pygame.display.set_mode(WINDOW_SIZE)
    pygame.display.set_caption("PathFinder")
    font = pygame.font.Font(None, 26)
    speed = 4
    last, last_sent = None, 0
    shown_jpeg, picture = None, None
    clock = pygame.time.Clock()
    # Promises to repeat the state below, so the rover stops soon after silence.
    rover.sendall(frame(HEARTBEATS))

    while True:
        for event in pygame.event.get():
            if event.type == pygame.QUIT:
                return
            if event.type == pygame.KEYDOWN:
                if event.key == pygame.K_ESCAPE:
                    return
                if pygame.K_1 <= event.key <= pygame.K_7:
                    speed = event.key - pygame.K_0
                if event.key == pygame.K_r:
                    status = video.latest()[1]
                    video.send(b"S" if status and status.get("recording") else b"R")
                if event.key == pygame.K_l:
                    video.send(b"L")

        command = read_keys(speed)
        now = pygame.time.get_ticks()
        if command != last or now - last_sent >= SEND_INTERVAL_MS:
            rover.sendall(command)
            last, last_sent = command, now
        jpeg, status, connected = video.latest()
        if jpeg is not shown_jpeg:
            shown_jpeg = jpeg
            try:
                picture = pygame.image.load(io.BytesIO(jpeg), "frame.jpg") if jpeg else None
            except pygame.error:
                pass  # keep the last good picture
        draw(screen, font, host, speed, picture, status, connected)
        clock.tick(60)


def main():
    parser = argparse.ArgumentParser(description="Drive the rover from the keyboard.")
    parser.add_argument("host", help="the rover's IP address")
    parser.add_argument("--port", type=int, default=PORT)
    args = parser.parse_args()

    try:
        rover = socket.create_connection((args.host, args.port), timeout=5)
    except OSError as e:
        sys.exit(f"Can't reach the rover at {args.host}:{args.port} ({e}). Is the rover program running?")

    video = VideoLink(args.host)
    video.start()

    with rover:
        rover.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        try:
            drive(rover, args.host, video)
        except KeyboardInterrupt:
            pass
        except OSError as e:
            sys.exit(f"Lost the connection to the rover ({e}).")
        finally:
            # The Python rover keeps running its last command after we leave.
            try:
                rover.sendall(LET_GO)
            except OSError:
                pass
            pygame.quit()


if __name__ == "__main__":
    main()

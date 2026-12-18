#!/usr/bin/env python3
"""
Station 4: Integrated UV Text OCR Reader with Pico Communication
Monitors Pico serial output and auto-captures when winning
"""

import cv2
import pytesseract
import numpy as np
from datetime import datetime
import os
import serial
import serial.tools.list_ports
import threading
import time

# Configure Tesseract path for Windows
pytesseract.pytesseract.tesseract_cmd = r'C:\Program Files\Tesseract-OCR\tesseract.exe'

class IntegratedOCR:
    def __init__(self, camera_index=0):
        """Initialize camera and serial"""
        self.camera_index = camera_index
        self.cap = None
        self.serial_port = None
        self.captured_text = ""
        self.running = False
        
    def find_pico(self):
        """Auto-detect Raspberry Pi Pico on serial ports"""
        ports = serial.tools.list_ports.comports()
        for port in ports:
            # Look for common Pico identifiers
            if 'USB Serial Device' in port.description or 'COM' in port.device:
                try:
                    ser = serial.Serial(port.device, 115200, timeout=1)
                    time.sleep(2)  # Wait for connection
                    return ser
                except:
                    continue
        return None
    
    def start_camera(self):
        """Initialize webcam"""
        self.cap = cv2.VideoCapture(self.camera_index)
        if not self.cap.isOpened():
            raise Exception("❌ Could not open camera. Check if camera is connected.")
        
        # Set camera properties
        self.cap.set(cv2.CAP_PROP_FRAME_WIDTH, 1280)
        self.cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 720)
        self.cap.set(cv2.CAP_PROP_AUTOFOCUS, 1)
        
        print("✅ Camera ready!")
    
    def start_serial(self, port=None):
        """Initialize serial connection to Pico"""
        if port:
            try:
                self.serial_port = serial.Serial(port, 115200, timeout=1)
                time.sleep(2)
                print(f"✅ Connected to Pico on {port}")
                return True
            except Exception as e:
                print(f"❌ Failed to connect to {port}: {e}")
                return False
        else:
            print("🔍 Auto-detecting Pico...")
            self.serial_port = self.find_pico()
            if self.serial_port:
                print(f"✅ Connected to Pico on {self.serial_port.port}")
                return True
            else:
                print("⚠️  Could not find Pico. Running in standalone mode.")
                return False
    
    def preprocess_for_ocr(self, frame):
        """Enhance image for better text reading"""
        # Convert to grayscale
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        
        # Increase contrast
        clahe = cv2.createCLAHE(clipLimit=2.0, tileGridSize=(8,8))
        contrast = clahe.apply(gray)
        
        # Reduce noise
        denoised = cv2.fastNlMeansDenoising(contrast, h=10)
        
        # Apply thresholding
        _, thresh = cv2.threshold(denoised, 0, 255, cv2.THRESH_BINARY + cv2.THRESH_OTSU)
        
        return thresh
    
    def read_text(self, frame):
        """Perform OCR on the frame"""
        processed = self.preprocess_for_ocr(frame)
        
        # OCR configuration for short codes/text
        config = r'--oem 3 --psm 6 -c tessedit_char_whitelist=ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/ '
        
        text = pytesseract.image_to_string(processed, config=config)
        text = text.strip().replace('\n', ' ')
        
        return text, processed
    
    def save_capture(self, original, processed, text):
        """Save captured images"""
        timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
        
        # Create captures folder if it doesn't exist
        os.makedirs("captures", exist_ok=True)
        
        cv2.imwrite(f"captures/original_{timestamp}.jpg", original)
        cv2.imwrite(f"captures/processed_{timestamp}.jpg", processed)
        
        # Save text to file
        with open(f"captures/result_{timestamp}.txt", "w") as f:
            f.write(text)
        
        print(f"💾 Saved to captures/ folder (timestamp: {timestamp})")
    
    def send_text_to_pico(self, text):
        """Send captured text back to Pico"""
        if self.serial_port and self.serial_port.is_open:
            try:
                # Send text with newline delimiter
                message = f"TEXT:{text}\n"
                self.serial_port.write(message.encode())
                self.serial_port.flush()
                print(f"📤 Sent to Pico: '{text}'")
                return True
            except Exception as e:
                print(f"❌ Failed to send to Pico: {e}")
                return False
        return False
    
    def serial_monitor_thread(self):
        """Background thread to monitor serial input from Pico"""
        print("🎧 Serial monitor thread started")
        
        while self.running:
            if self.serial_port and self.serial_port.is_open:
                try:
                    if self.serial_port.in_waiting > 0:
                        line = self.serial_port.readline().decode('utf-8', errors='ignore').strip()
                        
                        # Check for OCR request from Pico
                        if line == "OCR_REQUEST":
                            print("\n" + "="*60)
                            print("🎯 OCR REQUEST RECEIVED FROM PICO!")
                            print("="*60)
                            
                            # Capture current frame
                            ret, frame = self.cap.read()
                            if ret:
                                print("📸 Auto-capturing UV text...")
                                text, processed = self.read_text(frame)
                                
                                if text and len(text) > 0:
                                    self.captured_text = text
                                    print(f"✅ Text Captured: '{text}'")
                                    
                                    # Save capture
                                    self.save_capture(frame, processed, text)
                                    
                                    # Send back to Pico for LCD display
                                    self.send_text_to_pico(text)
                                else:
                                    print("⚠️  No text detected")
                                    self.send_text_to_pico("NO TEXT")
                            else:
                                print("❌ Failed to capture frame")
                                self.send_text_to_pico("CAPTURE FAIL")
                            
                            print("="*60 + "\n")
                        
                except Exception as e:
                    if self.running:  # Only print error if not shutting down
                        print(f"⚠️  Serial read error: {e}")
                    
            time.sleep(0.1)  # Small delay to prevent CPU spinning
    
    def run(self):
        """Main camera loop"""
        print("\n" + "="*60)
        print("🎯 STATION 4: INTEGRATED UV TEXT READER")
        print("="*60)
        print("\n📷 Camera Controls:")
        print("  [SPACE]  - Manual capture and read text")
        print("  [P]      - Toggle processed view")
        print("  [S]      - Save last capture")
        print("  [C]      - Clear last result")
        print("  [Q]      - Quit")
        print("\n💡 Auto-captures when Pico sends 'WIN' signal")
        print("-"*60 + "\n")
        
        self.running = True
        
        # Start serial monitoring thread
        if self.serial_port:
            serial_thread = threading.Thread(target=self.serial_monitor_thread, daemon=True)
            serial_thread.start()
        
        show_processed = False
        last_frame = None
        last_processed = None
        
        while self.running:
            ret, frame = self.cap.read()
            if not ret:
                print("❌ Failed to read from camera")
                break
            
            # Store for potential saving
            last_frame = frame.copy()
            
            # Choose what to display
            if show_processed:
                processed = self.preprocess_for_ocr(frame)
                display = cv2.cvtColor(processed, cv2.COLOR_GRAY2BGR)
                last_processed = processed
            else:
                display = frame.copy()
            
            # Get frame dimensions
            h, w = display.shape[:2]
            
            # Draw crosshair for alignment
            cv2.line(display, (w//2 - 100, h//2), (w//2 + 100, h//2), (0, 255, 0), 2)
            cv2.line(display, (w//2, h//2 - 100), (w//2, h//2 + 100), (0, 255, 0), 2)
            cv2.circle(display, (w//2, h//2), 150, (0, 255, 0), 2)
            
            # Add instructions overlay with semi-transparent background
            overlay = display.copy()
            cv2.rectangle(overlay, (5, 5), (650, 140), (0, 0, 0), -1)
            cv2.addWeighted(overlay, 0.7, display, 0.3, 0, display)
            
            # Add text instructions
            cv2.putText(display, "SPACE: Capture | P: Toggle | S: Save | Q: Quit", 
                       (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
            
            mode_text = "Mode: PROCESSED" if show_processed else "Mode: ORIGINAL"
            cv2.putText(display, mode_text, 
                       (10, 60), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (255, 255, 0), 2)
            
            # Serial connection status
            serial_status = "Serial: CONNECTED" if (self.serial_port and self.serial_port.is_open) else "Serial: STANDALONE"
            color = (0, 255, 0) if self.serial_port else (0, 165, 255)
            cv2.putText(display, serial_status, 
                       (10, 90), cv2.FONT_HERSHEY_SIMPLEX, 0.6, color, 2)
            
            # Show last captured text
            if self.captured_text:
                cv2.putText(display, f"Last: {self.captured_text}", 
                           (10, 120), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 255, 255), 2)
            
            # Display the frame
            cv2.imshow('Station 4 - UV Text OCR', display)
            
            # Handle keyboard input
            key = cv2.waitKey(1) & 0xFF
            
            if key == ord('q'):
                print("\n👋 Exiting...")
                self.running = False
                break
                
            elif key == ord(' '):
                print("\n📸 Manual capture - Reading text...")
                text, processed = self.read_text(frame)
                
                if text and len(text) > 0:
                    self.captured_text = text
                    print(f"✅ Text Captured: '{text}'")
                    
                    # Auto-save
                    self.save_capture(frame, processed, text)
                    
                    # Send to Pico if connected
                    if self.serial_port:
                        self.send_text_to_pico(text)
                else:
                    print("⚠️  No text detected - try adjusting lighting/position")
                    
            elif key == ord('p'):
                show_processed = not show_processed
                mode = "PROCESSED" if show_processed else "ORIGINAL"
                print(f"🔄 Switched to {mode} view")
                
            elif key == ord('s'):
                if last_frame is not None and self.captured_text:
                    if last_processed is None:
                        last_processed = self.preprocess_for_ocr(last_frame)
                    self.save_capture(last_frame, last_processed, self.captured_text)
                else:
                    print("⚠️  No capture to save yet - press SPACE first")
                    
            elif key == ord('c'):
                self.captured_text = ""
                print("🗑️  Cleared last result")
    
    def close(self):
        """Clean up resources"""
        self.running = False
        
        if self.cap:
            self.cap.release()
        
        if self.serial_port and self.serial_port.is_open:
            self.serial_port.close()
            print("✅ Serial connection closed")
            
        cv2.destroyAllWindows()
        print("✅ Camera closed")


def main():
    print("\n" + "="*60)
    print("🚀 STARTING INTEGRATED OCR SYSTEM")
    print("="*60)
    
    # Get COM port from user (optional)
    print("\n💡 Enter COM port (e.g., COM3) or press Enter for auto-detect:")
    port_input = input("Port: ").strip()
    
    # Create OCR reader
    reader = IntegratedOCR(camera_index=0)
    
    try:
        # Start camera
        reader.start_camera()
        
        # Start serial connection
        if port_input:
            reader.start_serial(port_input)
        else:
            reader.start_serial()
        
        # Run the main loop
        reader.run()
        
    except KeyboardInterrupt:
        print("\n⚠️  Interrupted by user")
        
    except Exception as e:
        print(f"\n❌ Error: {e}")
        print("\n💡 Troubleshooting tips:")
        print("   1. Check if Tesseract is installed")
        print("   2. Verify camera is connected and not in use")
        print("   3. Check Tesseract path in script (line 14)")
        print("   4. Ensure Pico is connected and programmed")
        
    finally:
        reader.close()


if __name__ == "__main__":
    main()
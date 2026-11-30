package com.mycompany.foxlift;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;
import java.time.LocalDate;
import java.time.LocalTime;
import java.time.format.DateTimeFormatter;
import java.util.Locale;

public class RegistroObjeto {

    private static final String ARCHIVO = "estomago.txt";
    private static final Object LOCK_ESTOMAGO = new Object();

    private static final DateTimeFormatter FORMATO_FECHA = DateTimeFormatter.ofPattern("dd/MM/yyyy");
    private static final DateTimeFormatter FORMATO_HORA = DateTimeFormatter.ofPattern("HH:mm:ss");

    /**
     * Guarda una captura en estomago.txt usando UTF-8 y sincronización global.
     */
    public int guardarObjeto(double distancia, String clasificacion) throws Exception {
        synchronized (LOCK_ESTOMAGO) {
            double distSegura = Double.isFinite(distancia) ? distancia : 0.0;
            String claseSegura = (clasificacion == null || clasificacion.isBlank())
                    ? "SIN_CLASIFICAR"
                    : clasificacion.trim();

            int id = obtenerSiguienteId();
            String fechaTexto = LocalDate.now().format(FORMATO_FECHA);
            String horaTexto = LocalTime.now().format(FORMATO_HORA);

            try (PrintWriter pw = new PrintWriter(
                    new OutputStreamWriter(new FileOutputStream(ARCHIVO, true), StandardCharsets.UTF_8))) {
                pw.printf(
                        Locale.US,
                        "ID: %d | Fecha: %s | Hora: %s | Distancia: %.2f cm | Estado: OBJETO DETECTADO | Clasificacion: %s%n",
                        id,
                        fechaTexto,
                        horaTexto,
                        distSegura,
                        claseSegura
                );
            }

            return id;
        }
    }

    /**
     * Cuenta las capturas válidas almacenadas en estomago.txt.
     */
    public int contarRegistros() {
        synchronized (LOCK_ESTOMAGO) {
            File archivo = new File(ARCHIVO);
            if (!archivo.exists() || archivo.length() == 0) {
                return 0;
            }

            int cantidad = 0;
            try (BufferedReader br = new BufferedReader(
                    new InputStreamReader(new FileInputStream(archivo), StandardCharsets.UTF_8))) {
                String linea;
                while ((linea = br.readLine()) != null) {
                    if (esRegistroValido(linea)) {
                        cantidad++;
                    }
                }
            } catch (Exception e) {
                System.out.println("Error consultando " + ARCHIVO + ": " + e.getMessage());
            }

            return cantidad;
        }
    }

    /**
     * Verifica que la línea contenga los campos mínimos de una captura válida.
     */
    private boolean esRegistroValido(String linea) {
        if (linea == null || linea.isBlank()) {
            return false;
        }
        return linea.startsWith("ID:")
                && linea.contains("Fecha:")
                && linea.contains("Hora:")
                && linea.contains("Distancia:")
                && linea.contains("Clasificacion:");
    }

    /**
     * Obtiene el próximo ID disponible dentro de LOCK_ESTOMAGO.
     */
    private int obtenerSiguienteId() {
        File archivo = new File(ARCHIVO);
        if (!archivo.exists() || archivo.length() == 0) {
            return 1;
        }

        int maxId = 0;
        try (BufferedReader br = new BufferedReader(
                new InputStreamReader(new FileInputStream(archivo), StandardCharsets.UTF_8))) {
            String linea;
            while ((linea = br.readLine()) != null) {
                if (linea.startsWith("ID:")) {
                    try {
                        String parteId = linea.substring(3).split("\\|")[0].trim();
                        int id = Integer.parseInt(parteId);
                        if (id > maxId) {
                            maxId = id;
                        }
                    } catch (NumberFormatException ignored) {
                    }
                }
            }
        } catch (Exception e) {
            System.out.println("Error obteniendo ID: " + e.getMessage());
        }

        return maxId + 1;
    }
}